#pragma once

#include <cstdint>
#include <vector>

/// One occupancy grid copied out of a ROS message, so the Qt code stays free of ROS types
struct AhMapSample {
  int width_cells = 0;
  int height_cells = 0;

  /// Meters per cell.
  double resolution_m = 0.0;

  /// Position in the vehicle's map frame of the lower-left corner of cell (0, 0)
  double origin_x_m = 0.0;
  double origin_y_m = 0.0;

  /// Row-major, row 0 at the lowest y. -1 is unknown, 0 to 100 is occupancy percent.
  std::vector<std::int8_t> cells;
};

/// Where a vehicle's map frame sits in the shared world frame, from tf2
struct AhMapPoseSample {
  double x_m = 0.0;
  double y_m = 0.0;
  double yaw_rad = 0.0;
};