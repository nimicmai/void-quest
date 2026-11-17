#pragma once

#include <string_view>

namespace voidenv {

inline bool IsEnvironmentScene(std::string_view name, bool includeMenu) {
  constexpr std::string_view suffix = "Environment";
  if (name.size() <= suffix.size() || !name.ends_with(suffix)) return false;
  bool menu = name.find("Menu") != std::string_view::npos;
  return !menu || includeMenu;
}

inline bool ShouldHideScene(std::string_view name, bool hideSong, bool hideMenu) {
  if (!IsEnvironmentScene(name, true)) return false;
  bool menu = name.find("Menu") != std::string_view::npos;
  return menu ? hideMenu : hideSong;
}

}
