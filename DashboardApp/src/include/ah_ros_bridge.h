#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "ah_map_sample.h"
#include "ah_px4_sample.h"

#include "nav_msgs/msg/occupancy_grid.hpp"
#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/compressed_image.hpp"
#include "std_msgs/msg/string.hpp"
#include "tf2_ros/buffer.h"
#include "tf2_ros/transform_listener.h"

/// Hosts the ah_dashboard rclcpp node and spins it on a background thread so
/// the UI event loop stays free. Does not depend on Qt.
class AhRosBridge {
 public:
  using ExecutorStoppedCallback = std::function<void()>;
  using StatusJsonCallback = std::function<void(const std::string& json)>;
  using VideoJpegCallback = std::function<void(std::vector<uint8_t> jpeg)>;
  using DetectionsJsonCallback = std::function<void(const std::string& json)>;
  using Px4OdometryCallback = std::function<void(const std::string& vehicle_namespace, AhPx4OdomSample sample)>;
  using Px4StatusCallback = std::function<void(const std::string& vehicle_namespace, AhPx4StatusSample sample)>;
  using Px4GpsCallback = std::function<void(const std::string& vehicle_namespace, AhPx4GpsSample sample)>;
  using MapCallback =
      std::function<void(const std::string& vehicle_namespace, nav_msgs::msg::OccupancyGrid::ConstSharedPtr map)>;
  using MapPoseCallback = std::function<void(const std::string& vehicle_namespace, AhMapPoseSample pose)>;

  struct Hooks {
    ExecutorStoppedCallback on_executor_stopped;
    StatusJsonCallback on_status_json;
    VideoJpegCallback on_video_jpeg;
    DetectionsJsonCallback on_detections_json;
    Px4OdometryCallback on_px4_odometry;
    Px4StatusCallback on_px4_status;
    Px4GpsCallback on_px4_gps;
    MapCallback on_map;
    MapPoseCallback on_map_pose;
  };

  static constexpr std::uint8_t DefaultRosDomainId = 42;
  static constexpr std::uint8_t MaxRosDomainId = 232;

  /// @param ros_domain_id DDS domain for this process.
  /// @param ros_namespace Node namespace (empty = root). Topics use relative
  ///        ah/... names so they become /{namespace}/ah/... when set.
  /// @param vehicle_namespaces PX4 graph namespaces, in display order. One
  ///        ah_dashboard_px4 node is created in each so relative fmu/out/...
  ///        names resolve under that vehicle. Empty becomes ah::kDefaultVehicleNamespace.
  /// @param hooks Optional status/video/PX4/stop callbacks. PX4 hooks receive
  ///        the vehicle namespace the sample came from.
  /// @param video_topic CompressedImage topic for the Video panel ([Camera] video_topic).
  ///        Empty means the default relative ah/video/compressed.
  /// @param map_topic OccupancyGrid topic under each vehicle namespace ([Map] topic)
  ///        Empty means ah::kDefaultMapTopic
  /// @param world_frame Shared TF frame the maps are placed in ([Map] world_frame)
  ///        Empty means ah::kDefaultWorldFrame
  /// @param map_frame Name of each vehicle's map frame without its namespace ([Map] frame)
  ///        Empty means ah::kDefaultMapFrame
  explicit AhRosBridge(std::uint8_t ros_domain_id, std::string ros_namespace = {},
                       std::vector<std::string> vehicle_namespaces = {}, Hooks hooks = {}, std::string video_topic = {},
                       std::string map_topic = {}, std::string world_frame = {}, std::string map_frame = {});
  ~AhRosBridge();

  AhRosBridge(const AhRosBridge&) = delete;
  AhRosBridge& operator=(const AhRosBridge&) = delete;

  [[nodiscard]] rclcpp::Node::SharedPtr Node() const { return node_; }

  [[nodiscard]] std::uint8_t RosDomainId() const { return ros_domain_id_; }

  [[nodiscard]] const std::string& RosNamespace() const { return ros_namespace_; }

  [[nodiscard]] const std::vector<std::string>& VehicleNamespaces() const { return vehicle_namespaces_; }

 private:
  struct Px4Link {
    std::string ns;
    rclcpp::Node::SharedPtr node;
    bool added = false;
    // Type-erased so this header stays free of px4_msgs. Real types live in the cpp.
    rclcpp::SubscriptionBase::SharedPtr odom_sub;
    rclcpp::SubscriptionBase::SharedPtr status_sub;
    rclcpp::SubscriptionBase::SharedPtr gps_sub;
    rclcpp::SubscriptionBase::SharedPtr map_sub;

    bool logged_odom = false;
    bool logged_status = false;
    bool logged_gps = false;
    bool logged_map = false;
  };

  [[nodiscard]] static std::uint8_t SanitizeDomainId(std::uint8_t ros_domain_id);
  void SetupSubscriptions();
  void SetupPx4Subscriptions(std::size_t index);
  void SetupMapPoseLookup();

  std::uint8_t ros_domain_id_;
  std::string ros_namespace_;
  std::vector<std::string> vehicle_namespaces_;
  Hooks hooks_;
  std::string video_topic_;
  std::string map_topic_;

  std::string world_frame_;
  std::string map_frame_;

  rclcpp::Node::SharedPtr node_;
  std::vector<Px4Link> px4_links_;

  std::unique_ptr<tf2_ros::Buffer> tf_buffer_;
  std::shared_ptr<tf2_ros::TransformListener> tf_listener_;
  rclcpp::TimerBase::SharedPtr map_pose_timer_;

  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr status_sub_;
  rclcpp::Subscription<sensor_msgs::msg::CompressedImage>::SharedPtr video_sub_;
  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr detections_sub_;
  std::shared_ptr<rclcpp::executors::SingleThreadedExecutor> executor_;
  std::thread spin_thread_;
};
