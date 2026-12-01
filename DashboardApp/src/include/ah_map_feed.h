#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QQuickImageProvider>
#include <QString>
#include <QtMath>

#include "ah_map_sample.h"

/// Latest map of one vehicle for QML ('image://ahmap/<vehicle namespace>/<mapId>').
/// ApplyMap is safe to invoke on the UI thread via QueuedConnection.
class AhMapFeed final : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString vehicleNamespace READ VehicleNamespace CONSTANT)
  Q_PROPERTY(bool hasMap READ HasMap NOTIFY MapChanged)
  Q_PROPERTY(int mapId READ MapId NOTIFY MapChanged)
  Q_PROPERTY(int mapWidth READ MapWidth NOTIFY MapChanged)
  Q_PROPERTY(int mapHeight READ MapHeight NOTIFY MapChanged)
  Q_PROPERTY(double resolution READ Resolution NOTIFY MapChanged)
  Q_PROPERTY(double originX READ OriginX NOTIFY MapChanged)
  Q_PROPERTY(double originY READ OriginY NOTIFY MapChanged)
  Q_PROPERTY(bool hasPose READ HasPose NOTIFY PoseChanged)
  Q_PROPERTY(double poseX READ PoseX NOTIFY PoseChanged)
  Q_PROPERTY(double poseY READ PoseY NOTIFY PoseChanged)
  Q_PROPERTY(double poseYawDegrees READ PoseYawDegrees NOTIFY PoseChanged)

 public:
  explicit AhMapFeed(QString vehicle_namespace, QObject* parent = nullptr);

  [[nodiscard]] QString VehicleNamespace() const { return vehicle_namespace_; }

  [[nodiscard]] bool HasMap() const { return has_map_; }

  [[nodiscard]] int MapId() const { return map_id_; }

  [[nodiscard]] int MapWidth() const { return map_width_; }

  [[nodiscard]] int MapHeight() const { return map_height_; }

  [[nodiscard]] double Resolution() const { return resolution_m_; }

  [[nodiscard]] double OriginX() const { return origin_x_m_; }

  [[nodiscard]] double OriginY() const { return origin_y_m_; }

  [[nodiscard]] bool HasPose() const { return has_pose_; }

  [[nodiscard]] double PoseX() const { return pose_.x_m; }

  [[nodiscard]] double PoseY() const { return pose_.y_m; }

  [[nodiscard]] double PoseYawDegrees() const { return qRadiansToDegrees(pose_.yaw_rad); }

  /// Thread-safe copy of the latest picture (for the image provider)
  [[nodiscard]] QImage CopyMap() const;

 public slots:
  void ApplyMap(const AhMapSample& sample);
  void ApplyPose(const AhMapPoseSample& pose);

 signals:
  void MapChanged();
  void PoseChanged();

 private:
  QString vehicle_namespace_;
  mutable QMutex mutex_;
  QImage map_;
  bool has_map_ = false;
  int map_id_ = 0;
  int map_width_ = 0;
  int map_height_ = 0;
  double resolution_m_ = 0.0;
  double origin_x_m_ = 0.0;
  double origin_y_m_ = 0.0;
  bool has_pose_ = false;
  AhMapPoseSample pose_;
};

/// Serves every vehicle's map to QML Image items. The id is "<vehicle namespace>/<mapId>"
class AhMapImageProvider final : public QQuickImageProvider {
 public:
  explicit AhMapImageProvider(const QList<AhMapFeed*>& feeds);

  QImage requestImage(const QString& id, QSize* size, const QSize& requested_size) override;

 private:
  QHash<QString, AhMapFeed*> feeds_by_namespace_;
};