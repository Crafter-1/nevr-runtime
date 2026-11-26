// plugin_manager_summary.h — the summary the PLUGINS tile's tip shows about the plugin manager rows (#1857).
//
// PURE and PCH-safe on purpose, like plugin_manager_model.h: std types and that header only, no windows.h, no Log, no
// globals, no I/O. boot.cpp builds the text once after the normal LoadPlugins() pass and publishes it to the tip hook
// (patch/plugins_tip.h, patch/menu_version_label.cpp); nothing here changes or writes anything.

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "runtime/ext/plugin_manager_model.h"

namespace nevr_pluginmgr {

// A count above this is written as "9999+": the tip has room for 63 bytes in all, and a count of any size a vector can
// have must not push the text past it. Three counts at this limit take 35 of the 41 bytes the summary has.
inline constexpr std::size_t kMaxShownCount = 9999;

namespace detail {
inline std::string Shown(std::size_t count) {
  if (count > kMaxShownCount) return std::to_string(kMaxShownCount) + "+";
  return std::to_string(count);
}
}  // namespace detail

/// "<loaded> of <enabled> loaded", then ", <failed> failed" when any failed; "no plugins configured" for an empty list and
/// "no plugins enabled" when every listed entry is `enabled: false`. The denominator is the enabled count, as in the loader's
/// "plugin load complete: <loaded>/<enabled> loaded" line, so the tile and the startup log agree and a disabled plugin (a choice
/// made in config.yaml, not a missing one) never reads as a failure. Counts only, so no name or reason from a config can reach
/// the tile, and printable ASCII (patch/ui_text.h).
inline std::string CardTextFromCounts(std::size_t loaded, std::size_t enabled, std::size_t failed, std::size_t listed) {
  if (listed == 0) return "no plugins configured";
  if (enabled == 0) return "no plugins enabled";
  std::string text = detail::Shown(loaded) + " of " + detail::Shown(enabled) + " loaded";
  if (failed > 0) text += ", " + detail::Shown(failed) + " failed";
  return text;
}

/// The summary of `rows` (BuildRows): a Disabled row is not enabled, so it is in neither count; a Pending row is enabled and not
/// loaded, and not failed.
inline std::string CardText(const std::vector<Row>& rows) {
  std::size_t loaded = 0;
  std::size_t enabled = 0;
  std::size_t failed = 0;
  for (const Row& row : rows) {
    if (row.state != RowState::Disabled) ++enabled;
    if (row.state == RowState::Loaded) ++loaded;
    if (row.state == RowState::Failed) ++failed;
  }
  return CardTextFromCounts(loaded, enabled, failed, rows.size());
}

}  // namespace nevr_pluginmgr
