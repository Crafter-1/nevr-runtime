#include "runtime/patch/menu_version_label.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <string>
#include <type_traits>

#include "core/build_identity.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/hook/hook_guard.h"
#include "runtime/hook/patching.h"
#include "runtime/log/boot_log_tee.h"
#include "runtime/patch/canvas_set_text.h"
#include "runtime/patch/menu_version_label_rules.h"
#include "runtime/patch/plugins_tip.h"

namespace nevr_menu_version_label {
namespace {

constexpr std::uint64_t kSetTextVA = nevr_canvas_set_text::kSetTextVA;
constexpr const auto& kSetTextPrologue = nevr_canvas_set_text::kSetTextPrologue;
static_assert(std::is_same_v<SetTextFn, nevr_canvas_set_text::SetTextFn>, "one SetText signature");

SetTextFn g_originalSetText = nullptr;
bool g_hooked = false;
std::atomic<TextFilter> g_filter{nullptr};
std::string g_label;  // fitted, set once at Install and read-only afterwards
std::atomic<unsigned> g_replaced{0};
nevr_plugins_tip::PublishedCaption g_pluginsCaption;  // the PLUGINS tile's caption, built once after LoadPlugins (#1857)

std::uint64_t SetTextHook(void* canvas, std::uint32_t handle, std::uint64_t item, const char* text) {
  if (const TextFilter filter = g_filter.load(std::memory_order_acquire)) text = filter(canvas, handle, item, text);
  // #1857: the game writes the PLUGINS tile's tip on every hover, so its write is the one swapped (a one-off write is lost). The
  // caption was built once after LoadPlugins and is only read here; IsPluginsTip compares the item first, and a caption that is
  // not published yet leaves the game's own tip. Not a SetTextFilter: that slot is the combat module's.
  if (nevr_plugins_tip::IsPluginsTip(item, text)) {
    const nevr_plugins_tip::Swap swap = nevr_plugins_tip::TrySwap(g_pluginsCaption, canvas, handle, item, text, g_originalSetText);
    if (swap.done) {
      Log(EchoVR::LogLevel::Debug, "[NEVR.PLUGINMGR] tip caption set handle=%u caption=%s result=%llu", handle, swap.caption.c_str(),
          static_cast<unsigned long long>(swap.result));
      return swap.result;
    }
  }
  // Every SetText call passes through here (the credits page sets text each frame), so the common case is one compare.
  if (item != kLobbyVersionItem) return g_originalSetText(canvas, handle, item, text);
  const char* replacement = ReplacementFor(item, text, g_label);
  if (replacement == nullptr) return g_originalSetText(canvas, handle, item, text);
  const std::uint64_t result = g_originalSetText(canvas, handle, item, replacement);
  Log(EchoVR::LogLevel::Info, "[NEVR.MENU] version label set item=lobby_version label=%s replaced_text=%s count=%u result=%llu",
      replacement, text, g_replaced.fetch_add(1, std::memory_order_relaxed) + 1, static_cast<unsigned long long>(result));
  return result;
}

}  // namespace

void Install(std::uintptr_t gameBase) {
  void* target = nevr::ResolveVA_Checked(gameBase, kSetTextVA);
  if (!nevr::ValidatePrologue(target, kSetTextPrologue.data(), kSetTextPrologue.size())) {
    nevr_boot_log_tee::TeeFprintf("[NEVR.MENU] warn; CCanvasUICS::SetText hook skipped va=0x%llx reason=prologue_mismatch\n",
                                  static_cast<unsigned long long>(kSetTextVA));
    return;
  }
  const std::string full = nevr_build_identity::MenuVersionLabel();
  g_label = FitLabel(full);
  g_originalSetText = reinterpret_cast<SetTextFn>(target);
  if (PatchDetour(&g_originalSetText, reinterpret_cast<PVOID>(&SetTextHook), "CCanvasUICS::SetText")) {
    g_hooked = true;
    nevr_boot_log_tee::TeeFprintf("[NEVR.MENU] info; CCanvasUICS::SetText hook installed va=0x%llx label=%s full_label=%s\n",
                                  static_cast<unsigned long long>(kSetTextVA), g_label.c_str(), full.c_str());
  }
}

void PublishPluginsSummary(const std::string& summary) {
  g_pluginsCaption.Publish(summary);
  if (!g_hooked) return;  // the hook was skipped (prologue mismatch or detour failure): the game keeps its own tip
  Log(EchoVR::LogLevel::Info,
      "[NEVR.PLUGINMGR] tile summary published \"%s\" (shown after the PLUGINS tile's tip whenever the game writes that tip; counts only, set once after the plugins loaded)",
      summary.c_str());
}

SetTextFn SetTextFilter(TextFilter filter) {
  if (!g_hooked) return nullptr;
  g_filter.store(filter, std::memory_order_release);
  return g_originalSetText;
}

}  // namespace nevr_menu_version_label
