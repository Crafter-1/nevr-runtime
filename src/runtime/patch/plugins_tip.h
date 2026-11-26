#pragma once
// #1857: the caption under the PLUGINS tile, apart from the hook that applies it (menu_version_label.cpp's CCanvasUICS::SetText
// detour) so it is unit-tested without the game.
//
// The game writes a tile's tip through CCanvasUICS::SetText, item `text` (0xc8c33e482e7606a4, the tooltip resource's element
// key), on every hover, so the game's own write is the one replaced (TrySwap). The match is on the item and the exact text, not
// on a canvas pointer, which is a run's value. The tip text below is the one the PLUGINS card carries; the card itself is not
// part of this header, so with no such card installed no write matches and the game's text is untouched.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>

#include "nevr/symbol_hash.h"

namespace nevr_plugins_tip {

// Symbol corpus: text, the tooltip resource's element key (checked against the measured value in the unit test).
inline constexpr std::uint64_t kTipItem = EchoVR::CSymbol64Hash("text");

// The tip of the PLUGINS card, as the game writes it on hover.
inline constexpr const char* kPluginsTipText = "Manage nEVR plugins";

// Between the tip and the summary in the caption.
inline constexpr const char* kSeparator = " - ";

// What the game's text slot takes (patch/ui_text.h kMaxTextBytes): a longer caption is cut, so the composer cuts it first.
inline constexpr std::size_t kMaxCaptionBytes = 63;

/// True for the game's write of the PLUGINS tile's tip: the `text` item with exactly that text. The item is compared first,
/// so every other SetText call (the credits page writes text each frame) costs one compare. The empty text the game writes on
/// leaving a tile, a null text and every other tile's tip are not.
inline bool IsPluginsTip(std::uint64_t item, const char* text) {
  return item == kTipItem && text != nullptr && std::strcmp(text, kPluginsTipText) == 0;
}

/// The caption to draw: the tip, then the summary after the separator, cut to kMaxCaptionBytes; the tip alone when there is
/// no summary.
inline std::string Compose(const std::string& summary) {
  if (summary.empty()) return kPluginsTipText;
  std::string caption = std::string(kPluginsTipText) + kSeparator + summary;
  if (caption.size() > kMaxCaptionBytes) caption.resize(kMaxCaptionBytes);
  return caption;
}

/// The caption, built once and read on every matching write. The loader's thread publishes it after LoadPlugins(); the game
/// thread reads it, so a reader gets one whole caption (a copy of at most 63 bytes, taken under the lock). Nothing is published
/// until the loader has run, and an empty summary publishes nothing: the game's own tip then stays.
class PublishedCaption {
 public:
  void Publish(const std::string& summary) {
    std::string caption = summary.empty() ? std::string() : Compose(summary);
    std::lock_guard<std::mutex> lock(mutex_);
    caption_ = std::move(caption);
  }
  std::string Read() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return caption_;
  }

 private:
  mutable std::mutex mutex_;
  std::string caption_;
};

/// What TrySwap did with one SetText call.
struct Swap {
  bool done = false;           // the call was the PLUGINS tile's tip, a caption is published, and `original` was called with it
  std::uint64_t result = 0;    // what `original` returned; meaningful only when done
  std::string caption;         // the text `original` was given; meaningful only when done
};

/// The swap the SetText detour makes: for the game's write of the PLUGINS tile's tip, call `original(canvas, handle, item,
/// caption)` with the published caption in place of `text`, passing the canvas, handle and item through, and hand back what it
/// returned. Any other call, and a tip written before a caption is published, is not done: the caller then makes its own call with
/// the game's text. `original` runs while the returned Swap's caption is alive, so the pointer it is given stays valid for the call.
template <class SetText>
Swap TrySwap(const PublishedCaption& published, void* canvas, std::uint32_t handle, std::uint64_t item, const char* text,
             SetText&& original) {
  Swap swap;
  if (!IsPluginsTip(item, text)) return swap;
  swap.caption = published.Read();
  if (swap.caption.empty()) return swap;
  swap.result = original(canvas, handle, item, swap.caption.c_str());
  swap.done = true;
  return swap;
}

}  // namespace nevr_plugins_tip
