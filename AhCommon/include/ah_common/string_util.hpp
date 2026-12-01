#pragma once

// Small string helpers shared by settings / ROS namespace handling (C++17).

#include <string>
#include <string_view>

namespace ah {

/// Characters stripped from both ends of INI keys/values (space, tab, quotes).
inline constexpr std::string_view TrimIniChars{" \t\""};

/// Remove any of @p chars_to_trim from both ends of @p full_string.
std::string Trim(const std::string& full_string, std::string_view chars_to_trim);

/// Sanitize ROS graph namespace: trim INI noise + slashes; reject "//" empty segments.
/// Empty result = root graph.
std::string SanitizeNamespace(const std::string& raw_namespace_setting);

/// Vehicle namespace used when no usable name is configured (the physical badger).
inline constexpr const char* kDefaultVehicleNamespace = "badger_physical_mark1_0";
/// Map topic for each vehicle is: /<vehicle namespace>/kDefaultMapTopic
inline constexpr const char* kDefaultMapTopic = "map";
/// Shared frame into which every vehicle's map is placed
inline constexpr const char* kDefaultWorldFrame = "world";
/// Frame of each vehicle's map is: <vehicle namespace>/kDefaultMapFrame (see ah_mapping)
inline constexpr const char* kDefaultMapFrame = "map";
/// Separates the vehicle namespace from the frame name in a TF frame id
inline constexpr char kFrameSeparator = '/';

}  // namespace ah
