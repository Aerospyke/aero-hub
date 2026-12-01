#include "ah_map_feed.h"

#include <QMutexLocker>
#include <QtGlobal>

#include <cstddef>
#include <utility>

namespace {

constexpr int UnknownCellValue = -1;
/// Occupancy percent above which a cell is drawn as an obstacle.
constexpr int OccupiedThresholdPercent = 50;
constexpr QRgb UnknownColor = qRgba(0, 0, 0, 0);
constexpr QRgb FreeColor = qRgba(0xE6, 0xEA, 0xEE, 0xFF);
constexpr QRgb OccupiedColor = qRgba(0x10, 0x18, 0x20, 0xFF);

QRgb ColorForCell(const int cell_value) {
  if (cell_value == UnknownCellValue) {
    return UnknownColor;
  }
  return cell_value > OccupiedThresholdPercent ? OccupiedColor : FreeColor;
}
}  // namespace

AhMapFeed::AhMapFeed(QString vehicle_namespace, QObject* parent)
    : QObject(parent), vehicle_namespace_(std::move(vehicle_namespace)) {}

QImage AhMapFeed::CopyMap() const {
  QMutexLocker lock(&mutex_);
  return map_;
}

void AhMapFeed::ApplyMap(const AhMapSample& sample) {
  const std::size_t expected_cells =
      static_cast<std::size_t>(sample.width_cells) * static_cast<std::size_t>(sample.height_cells);
  if (sample.width_cells <= 0 || sample.height_cells <= 0 || sample.cells.size() != expected_cells) {
    qWarning("AhMapFeed %s: ignoring map with bad size %dx%d (%d cells)", qPrintable(vehicle_namespace_),
             sample.width_cells, sample.height_cells, static_cast<int>(sample.cells.size()));
    return;
  }

  QImage image(sample.width_cells, sample.height_cells, QImage::Format_ARGB32);
  for (int row = 0; row < sample.height_cells; ++row) {
    // Grid row 0 is the lowest y, but an image's row 0 is the top, so write the rows upside down.
    auto* line = reinterpret_cast<QRgb*>(image.scanLine(sample.height_cells - 1 - row));
    const std::size_t row_start = static_cast<std::size_t>(row) * static_cast<std::size_t>(sample.width_cells);
    for (int column = 0; column < sample.width_cells; ++column) {
      line[column] = ColorForCell(sample.cells[row_start + static_cast<std::size_t>(column)]);
    }
  }

  {
    QMutexLocker lock(&mutex_);
    map_ = std::move(image);
  }

  map_width_ = sample.width_cells;
  map_height_ = sample.height_cells;
  resolution_m_ = sample.resolution_m;
  origin_x_m_ = sample.origin_x_m;
  origin_y_m_ = sample.origin_y_m;
  if (!has_map_) {
    has_map_ = true;
    qInfo("AhMapFeed %s: first map %dx%d cells", qPrintable(vehicle_namespace_), map_width_, map_height_);
  }
  ++map_id_;
  emit MapChanged();
}

void AhMapFeed::ApplyPose(const AhMapPoseSample& pose) {
  // The same transform arrives every second, so only tell QML when it actually changes.
  if (has_pose_ && pose.x_m == pose_.x_m && pose.y_m == pose_.y_m && pose.yaw_rad == pose_.yaw_rad) {
    return;
  }
  pose_ = pose;
  if (!has_pose_) {
    has_pose_ = true;
    qInfo("AhMapFeed %s: map frame is in the world at x %.2f m, y %.2f m, yaw %.1f degrees",
          qPrintable(vehicle_namespace_), pose.x_m, pose.y_m, qRadiansToDegrees(pose.yaw_rad));
  }
  emit PoseChanged();
}

AhMapImageProvider::AhMapImageProvider(const QList<AhMapFeed*>& feeds)
    : QQuickImageProvider(QQuickImageProvider::Image) {
  for (AhMapFeed* feed : feeds) {
    feeds_by_namespace_.insert(feed->VehicleNamespace(), feed);
  }
}

QImage AhMapImageProvider::requestImage(const QString& id, QSize* size, const QSize& /* requested_size */) {
  const QString vehicle_namespace = id.section('/', 0, 0);
  const auto iterator = feeds_by_namespace_.constFind(vehicle_namespace);
  if (iterator == feeds_by_namespace_.constEnd()) {
    return {};
  }

  QImage image = iterator.value()->CopyMap();
  if (!image.isNull() && size != nullptr) {
    *size = image.size();
  }
  return image;
}
