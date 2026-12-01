#include "ah_ros_bridge.h"

#include "ah_common/string_util.hpp"
#include "ah_ros_names.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <utility>

#include <rclcpp/expand_topic_or_service_name.hpp>
#include <rclcpp/init_options.hpp>
#include <rclcpp/qos.hpp>

#include "geometry_msgs/msg/quaternion.hpp"
#include "px4_msgs/msg/sensor_gps.hpp"
#include "px4_msgs/msg/vehicle_odometry.hpp"
#include "px4_msgs/msg/vehicle_status.hpp"

namespace {

AhPx4OdomSample MakeOdomSample(const px4_msgs::msg::VehicleOdometry& msg) {
  AhPx4OdomSample sample;
  sample.north_m = msg.position[0];
  sample.east_m = msg.position[1];
  sample.down_m = msg.position[2];
  sample.position_valid = std::isfinite(sample.north_m) && std::isfinite(sample.east_m) && std::isfinite(sample.down_m);

  sample.velocity_north_mps = msg.velocity[0];
  sample.velocity_east_mps = msg.velocity[1];
  sample.velocity_down_mps = msg.velocity[2];
  sample.velocity_valid = msg.velocity_frame == px4_msgs::msg::VehicleOdometry::VELOCITY_FRAME_NED &&
                          std::isfinite(sample.velocity_north_mps) && std::isfinite(sample.velocity_east_mps) &&
                          std::isfinite(sample.velocity_down_mps);

  AhPx4Attitude attitude;
  sample.attitude_valid = AhPx4AttitudeFromQuaternion(msg.q[0], msg.q[1], msg.q[2], msg.q[3], attitude);
  if (sample.attitude_valid) {
    sample.roll_deg = attitude.roll_deg;
    sample.pitch_deg = attitude.pitch_deg;
    sample.heading_deg = attitude.heading_deg;
  }
  return sample;
}

// PX4 publishes sensor streams best-effort. A reliable subscriber matches nothing.
// Keep-last + volatile is the ROS 2 sensor-data profile from the PX4 user guide.
// A volatile subscriber still matches a transient-local publisher.
rclcpp::QoS Px4SensorQos() {
  rclcpp::QoS qos(rclcpp::KeepLast(5));
  qos.best_effort();
  qos.durability_volatile();
  return qos;
}

// slam_toolbox publishes the map reliable and transient-local
// Matching transient_local means AeroHub still receives the last map when it starts late.
rclcpp::QoS MapQos() {
  rclcpp::QoS qos(rclcpp::KeepLast(1));
  qos.reliable();
  qos.transient_local();
  return qos;
}

/// How often each vehicle's map frame is looked up in the world frame.
constexpr std::chrono::seconds MapPoseLookupPeriod{1};

/// Rotation about the vertical axis of a quaternion, in radians.
double YawFromQuaternion(const geometry_msgs::msg::Quaternion& quaternion) {
  return std::atan2(2.0 * (quaternion.w * quaternion.z + quaternion.x * quaternion.y),
                    1.0 - 2.0 * (quaternion.y * quaternion.y + quaternion.z * quaternion.z));
}

std::vector<std::string> NormalizeVehicleNamespaces(std::vector<std::string> raw) {
  std::vector<std::string> names;
  names.reserve(raw.size());
  for (std::string& name : raw) {
    std::string ns = ah::SanitizeNamespace(std::move(name));
    if (ns.empty() || std::find(names.begin(), names.end(), ns) != names.end()) {
      continue;
    }
    names.push_back(std::move(ns));
  }
  if (names.empty()) {
    names.emplace_back(ah::kDefaultVehicleNamespace);
  }
  return names;
}

}  // namespace

AhRosBridge::AhRosBridge(std::uint8_t ros_domain_id, std::string ros_namespace,
                         std::vector<std::string> vehicle_namespaces, Hooks hooks, std::string video_topic,
                         std::string map_topic, std::string world_frame, std::string map_frame)
    : ros_domain_id_(SanitizeDomainId(ros_domain_id)),
      ros_namespace_(ah::SanitizeNamespace(std::move(ros_namespace))),
      vehicle_namespaces_(NormalizeVehicleNamespaces(std::move(vehicle_namespaces))),
      hooks_(std::move(hooks)),
      video_topic_(video_topic.empty() ? std::string(ah_ros_names::VideoCompressedTopic) : std::move(video_topic)),
      map_topic_(map_topic.empty() ? std::string(ah::kDefaultMapTopic) : std::move(map_topic)),
      world_frame_(world_frame.empty() ? std::string(ah::kDefaultWorldFrame) : std::move(world_frame)),
      map_frame_(map_frame.empty() ? std::string(ah::kDefaultMapFrame) : std::move(map_frame)) {
  if (!rclcpp::ok()) {
    rclcpp::InitOptions init_options;
    init_options.set_domain_id(static_cast<size_t>(ros_domain_id_));
    rclcpp::init(0, nullptr, init_options);
  }

  // Namespace applied here; relative topic names pick it up (not absolute /ah/...).
  node_ = std::make_shared<rclcpp::Node>("ah_dashboard", ros_namespace_);

  SetupSubscriptions();
  SetupMapPoseLookup();

  executor_ = std::make_shared<rclcpp::executors::SingleThreadedExecutor>();
  executor_->add_node(node_);

  // One node per vehicle so relative fmu/out/... names resolve under that
  // namespace. The dashboard's own ah/... graph stays on ros_namespace_.
  // A vehicle that fails to attach does not stop the others.
  px4_links_.reserve(vehicle_namespaces_.size());
  for (const std::string& ns : vehicle_namespaces_) {
    try {
      auto px4_node = std::make_shared<rclcpp::Node>("ah_dashboard_px4", ns);
      px4_links_.push_back(Px4Link{});
      Px4Link& link = px4_links_.back();
      link.ns = ns;
      link.node = std::move(px4_node);
      SetupPx4Subscriptions(px4_links_.size() - 1);
      executor_->add_node(link.node);
      link.added = true;
    } catch (const std::exception& ex) {
      std::cerr << "AhRosBridge: PX4 node for \"" << ns << "\" unavailable (" << ex.what()
                << "); other vehicles continue\n";
      if (!px4_links_.empty() && px4_links_.back().ns == ns && !px4_links_.back().added) {
        px4_links_.back().odom_sub.reset();
        px4_links_.back().status_sub.reset();
        px4_links_.back().gps_sub.reset();
        px4_links_.back().map_sub.reset();
        px4_links_.back().node.reset();
        px4_links_.pop_back();
      }
    }
  }

  spin_thread_ = std::thread([this]() {
    RCLCPP_INFO(node_->get_logger(), "ah_dashboard online — domain=%u namespace=\"%s\" (fqn=%s)",
                static_cast<unsigned>(ros_domain_id_), ros_namespace_.c_str(), node_->get_fully_qualified_name());
    executor_->spin();
    RCLCPP_INFO(node_->get_logger(), "ah_dashboard executor stopped");

    if (hooks_.on_executor_stopped) {
      hooks_.on_executor_stopped();
    }
  });
}

void AhRosBridge::SetupSubscriptions() {
  rclcpp::QoS status_qos(rclcpp::KeepLast(1));
  status_qos.reliable();

  status_sub_ = node_->create_subscription<std_msgs::msg::String>(ah_ros_names::StatusTopic, status_qos,
                                                                  [this](const std_msgs::msg::String::SharedPtr msg) {
                                                                    if (hooks_.on_status_json && msg) {
                                                                      hooks_.on_status_json(msg->data);
                                                                    }
                                                                  });

  rclcpp::QoS video_qos(rclcpp::KeepLast(1));
  video_qos.best_effort();

  video_sub_ = node_->create_subscription<sensor_msgs::msg::CompressedImage>(
      video_topic_, video_qos, [this](const sensor_msgs::msg::CompressedImage::SharedPtr msg) {
        if (!hooks_.on_video_jpeg || !msg || msg->data.empty()) {
          return;
        }
        hooks_.on_video_jpeg(msg->data);
      });

  // YOLO detections (Task_34): best-effort latest JSON from ah_yolo.
  detections_sub_ = node_->create_subscription<std_msgs::msg::String>(
      ah_ros_names::DetectionsTopic, video_qos, [this](const std_msgs::msg::String::SharedPtr msg) {
        if (hooks_.on_detections_json && msg) {
          hooks_.on_detections_json(msg->data);
        }
      });

  RCLCPP_INFO(node_->get_logger(), "subscribed to %s + %s + %s (relative; under node namespace)",
              ah_ros_names::StatusTopic, video_topic_.c_str(), ah_ros_names::DetectionsTopic);
}

void AhRosBridge::SetupPx4Subscriptions(std::size_t index) {
  if (index >= px4_links_.size() || !px4_links_[index].node) {
    return;
  }

  const rclcpp::QoS px4_qos = Px4SensorQos();
  const std::string ns = px4_links_[index].ns;
  const rclcpp::Node::SharedPtr px4_node = px4_links_[index].node;
  const auto LogResolved = [px4_node](const char* relative_topic) {
    try {
      const std::string resolved =
          rclcpp::expand_topic_or_service_name(relative_topic, px4_node->get_name(), px4_node->get_namespace(), false);
      RCLCPP_INFO(px4_node->get_logger(), "PX4 subscribe %s -> %s (best_effort, volatile, keep_last)", relative_topic,
                  resolved.c_str());
    } catch (const std::exception& ex) {
      RCLCPP_ERROR(px4_node->get_logger(), "PX4 topic %s did not resolve: %s", relative_topic, ex.what());
    }
  };

  try {
    LogResolved(ah_ros_names::Px4VehicleOdometryTopic);
    px4_links_[index].odom_sub = px4_node->create_subscription<px4_msgs::msg::VehicleOdometry>(
        ah_ros_names::Px4VehicleOdometryTopic, px4_qos,
        [this, index, ns](const px4_msgs::msg::VehicleOdometry::SharedPtr msg) {
          if (!msg || index >= px4_links_.size()) {
            return;
          }
          try {
            const AhPx4OdomSample sample = MakeOdomSample(*msg);
            if (!px4_links_[index].logged_odom) {
              px4_links_[index].logged_odom = true;
              RCLCPP_INFO(px4_links_[index].node->get_logger(),
                          "PX4 odometry live N=%.2f E=%.2f D=%.2f heading=%.1f roll=%.1f pitch=%.1f", sample.north_m,
                          sample.east_m, sample.down_m, sample.heading_deg, sample.roll_deg, sample.pitch_deg);
            }
            if (hooks_.on_px4_odometry) {
              hooks_.on_px4_odometry(ns, sample);
            }
          } catch (const std::exception& ex) {
            RCLCPP_ERROR(px4_links_[index].node->get_logger(), "PX4 odometry callback: %s", ex.what());
          } catch (...) {
            RCLCPP_ERROR(px4_links_[index].node->get_logger(), "PX4 odometry callback failed");
          }
        });
  } catch (const std::exception& ex) {
    RCLCPP_ERROR(px4_node->get_logger(), "PX4 odometry subscribe failed: %s", ex.what());
  }

  try {
    LogResolved(ah_ros_names::Px4VehicleStatusTopic);
    px4_links_[index].status_sub = px4_node->create_subscription<px4_msgs::msg::VehicleStatus>(
        ah_ros_names::Px4VehicleStatusTopic, px4_qos,
        [this, index, ns](const px4_msgs::msg::VehicleStatus::SharedPtr msg) {
          if (!msg || index >= px4_links_.size()) {
            return;
          }
          try {
            AhPx4StatusSample sample;
            sample.arming_state = msg->arming_state;
            sample.nav_state = msg->nav_state;
            sample.system_id = msg->system_id;
            sample.vehicle_type = msg->vehicle_type;
            sample.is_vtol = msg->is_vtol;
            if (!px4_links_[index].logged_status) {
              px4_links_[index].logged_status = true;
              RCLCPP_INFO(px4_links_[index].node->get_logger(),
                          "PX4 status live arming=%u nav=%u system_id=%u vehicle_type=%u vtol=%d",
                          static_cast<unsigned>(sample.arming_state), static_cast<unsigned>(sample.nav_state),
                          static_cast<unsigned>(sample.system_id), static_cast<unsigned>(sample.vehicle_type),
                          sample.is_vtol ? 1 : 0);
            }
            if (hooks_.on_px4_status) {
              hooks_.on_px4_status(ns, sample);
            }
          } catch (const std::exception& ex) {
            RCLCPP_ERROR(px4_links_[index].node->get_logger(), "PX4 status callback: %s", ex.what());
          } catch (...) {
            RCLCPP_ERROR(px4_links_[index].node->get_logger(), "PX4 status callback failed");
          }
        });
  } catch (const std::exception& ex) {
    RCLCPP_ERROR(px4_node->get_logger(), "PX4 status subscribe failed: %s", ex.what());
  }

  try {
    LogResolved(ah_ros_names::Px4VehicleGpsTopic);
    px4_links_[index].gps_sub = px4_node->create_subscription<px4_msgs::msg::SensorGps>(
        ah_ros_names::Px4VehicleGpsTopic, px4_qos, [this, index, ns](const px4_msgs::msg::SensorGps::SharedPtr msg) {
          if (!msg || index >= px4_links_.size()) {
            return;
          }
          try {
            AhPx4GpsSample sample;
            sample.fix_type = msg->fix_type;
            sample.satellites_used = static_cast<int>(msg->satellites_used);
            if (!px4_links_[index].logged_gps) {
              px4_links_[index].logged_gps = true;
              RCLCPP_INFO(px4_links_[index].node->get_logger(), "PX4 GPS live fix_type=%u satellites=%d",
                          static_cast<unsigned>(sample.fix_type), sample.satellites_used);
            }
            if (hooks_.on_px4_gps) {
              hooks_.on_px4_gps(ns, sample);
            }
          } catch (const std::exception& ex) {
            RCLCPP_ERROR(px4_links_[index].node->get_logger(), "PX4 GPS callback: %s", ex.what());
          } catch (...) {
            RCLCPP_ERROR(px4_links_[index].node->get_logger(), "PX4 GPS callback failed");
          }
        });
  } catch (const std::exception& ex) {
    RCLCPP_ERROR(px4_node->get_logger(), "PX4 GPS subscribe failed: %s", ex.what());
  }

  // Per-vehicle map from slam_toolbox: relative topic, so /<vehicle namespace>/<map topic>.
  try {
    RCLCPP_INFO(px4_node->get_logger(), "map subscribe %s/%s (reliable, transient_local, keep_last 1)",
                px4_node->get_namespace(), map_topic_.c_str());
    px4_links_[index].map_sub = px4_node->create_subscription<nav_msgs::msg::OccupancyGrid>(
        map_topic_, MapQos(), [this, index, ns](const nav_msgs::msg::OccupancyGrid::ConstSharedPtr msg) {
          if (!msg || index >= px4_links_.size()) {
            return;
          }
          if (!px4_links_[index].logged_map) {
            px4_links_[index].logged_map = true;
            RCLCPP_INFO(px4_links_[index].node->get_logger(), "map live %ux%u cells at %.3f m per cell",
                        msg->info.width, msg->info.height, msg->info.resolution);
          }
          if (hooks_.on_map) {
            hooks_.on_map(ns, msg);
          }
        });
  } catch (const std::exception& ex) {
    RCLCPP_ERROR(px4_node->get_logger(), "map subscribe failed: %s", ex.what());
  }
}

// Looks up where each vehicle's map frame sits in the world frame. The transform comes from /tf
// (a static transform publisher in the run script), so a vehicle without one is retried every tick.
void AhRosBridge::SetupMapPoseLookup() {
  tf_buffer_ = std::make_unique<tf2_ros::Buffer>(node_->get_clock());
  tf_listener_ = std::make_shared<tf2_ros::TransformListener>(*tf_buffer_, node_, false);
  map_pose_timer_ = node_->create_wall_timer(MapPoseLookupPeriod, [this]() {
    if (!hooks_.on_map_pose) {
      return;
    }
    for (const std::string& ns : vehicle_namespaces_) {
      const std::string map_frame = ns + ah::kFrameSeparator + map_frame_;
      try {
        const geometry_msgs::msg::TransformStamped transform =
            tf_buffer_->lookupTransform(world_frame_, map_frame, tf2::TimePointZero);
        AhMapPoseSample pose;
        pose.x_m = transform.transform.translation.x;
        pose.y_m = transform.transform.translation.y;
        pose.yaw_rad = YawFromQuaternion(transform.transform.rotation);
        hooks_.on_map_pose(ns, pose);
      } catch (const tf2::TransformException&) {
        // This vehicle's map frame is not published yet, so try again on the next tick.
      }
    }
  });
}

AhRosBridge::~AhRosBridge() {
  if (executor_) {
    executor_->cancel();
  }
  if (spin_thread_.joinable()) {
    spin_thread_.join();
  }
  if (executor_ && node_) {
    executor_->remove_node(node_);
  }
  for (Px4Link& link : px4_links_) {
    if (executor_ && link.added && link.node) {
      executor_->remove_node(link.node);
    }
  }
  status_sub_.reset();
  video_sub_.reset();
  detections_sub_.reset();
  map_pose_timer_.reset();
  tf_listener_.reset();
  tf_buffer_.reset();
  for (Px4Link& link : px4_links_) {
    link.odom_sub.reset();
    link.status_sub.reset();
    link.gps_sub.reset();
    link.map_sub.reset();
    link.node.reset();
  }
  px4_links_.clear();
  node_.reset();
  executor_.reset();

  if (rclcpp::ok()) {
    rclcpp::shutdown();
  }
}

std::uint8_t AhRosBridge::SanitizeDomainId(std::uint8_t ros_domain_id) {
  if (ros_domain_id > MaxRosDomainId) {
    std::cerr << "AhRosBridge: invalid ROS domain id " << static_cast<int>(ros_domain_id) << " (valid range 0–"
              << static_cast<int>(MaxRosDomainId) << "); using default " << static_cast<int>(DefaultRosDomainId)
              << '\n';
    return DefaultRosDomainId;
  }
  return ros_domain_id;
}
