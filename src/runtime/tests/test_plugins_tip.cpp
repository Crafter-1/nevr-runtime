// #1857, docs/standards/logging.md ([NEVR.PLUGINMGR]): the PLUGINS tile's tip caption, as pure logic.
//   - ext/plugin_manager_summary.h: the counts the caption shows (loaded of enabled, failed; "no plugins configured" for an empty list, "no plugins enabled"
//     when every listed entry is disabled), from the plugin manager rows;
//   - patch/plugins_tip.h: is this CCanvasUICS::SetText call the game writing the PLUGINS tile's tip, the composed caption
//     (the tip, a separator, the summary, at most the 63 bytes the UI text slot takes), and the once-built caption the
//     hook reads on every matching write.
// No game and no hook. The strings below are the ones a live run wrote through the SetText hook (the tip of each main-menu
// tile on hover, and the empty text on leaving it).

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "nevr/symbol_hash.h"
#include "runtime/ext/plugin_manager_model.h"
#include "runtime/ext/plugin_manager_summary.h"
#include "runtime/patch/plugins_tip.h"

namespace {

using nevr_pluginmgr::CardText;
using nevr_pluginmgr::CardTextFromCounts;
using nevr_pluginmgr::Row;
using nevr_pluginmgr::RowState;
using nevr_plugins_tip::Compose;
using nevr_plugins_tip::IsPluginsTip;
using nevr_plugins_tip::kMaxCaptionBytes;
using nevr_plugins_tip::kPluginsTipText;
using nevr_plugins_tip::kTipItem;
using nevr_plugins_tip::PublishedCaption;
using nevr_plugins_tip::Swap;
using nevr_plugins_tip::TrySwap;

constexpr uint64_t kMeasuredTextItem = 0xc8c33e482e7606a4ULL;  // the `text` element key of the tooltip resource
constexpr size_t kUiTextSlotBytes = 63;                         // patch/ui_text.h kMaxTextBytes
constexpr const char* kSummary = "1 of 3 loaded, 1 failed";
constexpr const char* kNoText = nullptr;

// The tip of every other tile a live run wrote on hover.
constexpr const char* kOtherTips[] = {"Start tutorial for new players", "Join a multiplayer lobby",
                                      "Create a private match",         "Join a match with an invite code",
                                      "View information on the current season", "Open help and social links",
                                      "View the latest news on Echo VR", "Quit the game"};

std::vector<Row> RowsOf(size_t loaded, size_t disabled, size_t failed, size_t pending) {
  std::vector<Row> rows;
  auto add = [&rows](size_t n, RowState state) {
    for (size_t i = 0; i < n; ++i) {
      Row row;
      row.name = "plugin" + std::to_string(rows.size());
      row.state = state;
      rows.push_back(row);
    }
  };
  add(loaded, RowState::Loaded);
  add(disabled, RowState::Disabled);
  add(failed, RowState::Failed);
  add(pending, RowState::Pending);
  return rows;
}

bool PrintableAscii(const std::string& s) {
  for (const char c : s) {
    if (c < 0x20 || c > 0x7e) return false;
  }
  return true;
}

// ---- the summary ------------------------------------------------------------------------------------------------------

TEST(PluginCardText, NoEntriesSaysNoPluginsAreConfigured) { EXPECT_EQ(CardText({}), "no plugins configured"); }

TEST(PluginCardText, OneLoadedOfOne) { EXPECT_EQ(CardText(RowsOf(1, 0, 0, 0)), "1 of 1 loaded"); }

TEST(PluginCardText, NoneLoadedOfTwoEnabledWithTwoFailed) { EXPECT_EQ(CardText(RowsOf(0, 1, 2, 0)), "0 of 2 loaded, 2 failed"); }

TEST(PluginCardText, OneLoadedOneDisabledOneFailed) { EXPECT_EQ(CardText(RowsOf(1, 1, 1, 0)), "1 of 2 loaded, 1 failed"); }

// The loader's "plugin load complete: <loaded>/<enabled> loaded" line counts the enabled entries; the tile does the same.
TEST(PluginCardText, DisabledEntriesAreNotInTheDenominator) { EXPECT_EQ(CardText(RowsOf(1, 3, 0, 0)), "1 of 1 loaded"); }

TEST(PluginCardText, EveryEntryDisabledIsNotAFailureNorUnconfigured) {
  EXPECT_EQ(CardText(RowsOf(0, 2, 0, 0)), "no plugins enabled");
}

TEST(PluginCardText, PendingOnlyIsNotAFailure) { EXPECT_EQ(CardText(RowsOf(0, 0, 0, 2)), "0 of 2 loaded"); }

TEST(PluginCardText, TheFailedClauseIsLeftOutWhenNothingFailed) {
  EXPECT_EQ(CardText(RowsOf(2, 1, 0, 1)).find("failed"), std::string::npos);
}

TEST(PluginCardText, ACountPastTheShownLimitIsWrittenWithAPlus) {
  EXPECT_EQ(CardTextFromCounts(9999, 9999, 0, 9999), "9999 of 9999 loaded");
  EXPECT_EQ(CardTextFromCounts(10000, 10000, 10000, 10000), "9999+ of 9999+ loaded, 9999+ failed");
  EXPECT_EQ(CardText(RowsOf(10000, 0, 0, 0)), "9999+ of 9999+ loaded");
}

TEST(PluginCardText, AnyCountStaysShortPrintableAscii) {
  const size_t counts[] = {0, 1, 9, 10, 99, 9999, 10000, 123456789, std::numeric_limits<size_t>::max() / 2};
  for (const size_t loaded : counts) {
    for (const size_t failed : counts) {
      const std::string text = CardTextFromCounts(loaded, loaded + failed, failed, loaded + failed);
      EXPECT_TRUE(PrintableAscii(text)) << text;
      EXPECT_LE(Compose(text).size(), kUiTextSlotBytes) << text;
      EXPECT_EQ(Compose(text), std::string(kPluginsTipText) + " - " + text) << "the summary was cut: " << text;
    }
  }
}

// ---- the caption -------------------------------------------------------------------------------------------------------

TEST(PluginsTipConstants, TheTipItemIsTheMeasuredTextElement) {
  EXPECT_EQ(kTipItem, kMeasuredTextItem);
  EXPECT_EQ(kTipItem, EchoVR::CSymbol64Hash("text"));
}

TEST(PluginsTipConstants, TheTipTextIsWhatTheOverrideSetGivesTheCard) { EXPECT_STREQ(kPluginsTipText, "Manage nEVR plugins"); }

TEST(PluginsTipConstants, TheCaptionLimitIsTheUiTextSlot) { EXPECT_EQ(kMaxCaptionBytes, kUiTextSlotBytes); }

TEST(PluginsTipCompose, TheCaptionKeepsTheTipAndAddsTheSummaryAfterTheSeparator) {
  EXPECT_EQ(Compose(kSummary), "Manage nEVR plugins - 1 of 3 loaded, 1 failed");
}

TEST(PluginsTipCompose, WithoutASummaryTheTipIsUnchanged) { EXPECT_EQ(Compose(""), kPluginsTipText); }

TEST(PluginsTipCompose, ASummaryOfExactlyTheRoomLeftFits) {
  const size_t room = kMaxCaptionBytes - (std::string(kPluginsTipText) + " - ").size();
  const std::string summary(room, 'x');
  EXPECT_EQ(Compose(summary).size(), kMaxCaptionBytes);
  EXPECT_EQ(Compose(summary), std::string(kPluginsTipText) + " - " + summary);
}

TEST(PluginsTipCompose, ASummaryOneByteOverIsCutToTheLimitAndKeepsTheTip) {
  const size_t room = kMaxCaptionBytes - (std::string(kPluginsTipText) + " - ").size();
  const std::string summary(room + 1, 'x');
  const std::string caption = Compose(summary);
  EXPECT_EQ(caption.size(), kMaxCaptionBytes);
  EXPECT_EQ(caption.rfind(std::string(kPluginsTipText) + " - ", 0), 0u);
}

TEST(PluginsTipCompose, AVeryLongSummaryNeverPassesTheLimit) {
  EXPECT_LE(Compose(std::string(100000, 'y')).size(), kMaxCaptionBytes);
}

TEST(PluginsTipCompose, TheComposedCaptionIsNotTakenForTheGamesWriteAgain) {
  EXPECT_FALSE(IsPluginsTip(kTipItem, Compose(kSummary).c_str()));
}

// ---- which write is the PLUGINS tile's tip -----------------------------------------------------------------------------

TEST(PluginsTip, TheGamesWriteOfThePluginsTipIsOurs) { EXPECT_TRUE(IsPluginsTip(kTipItem, kPluginsTipText)); }

TEST(PluginsTip, EveryOtherTilesTipIsLeftAlone) {
  for (const char* tip : kOtherTips) EXPECT_FALSE(IsPluginsTip(kTipItem, tip)) << tip;
}

TEST(PluginsTip, TheEmptyTextOfLeavingATileStaysEmpty) { EXPECT_FALSE(IsPluginsTip(kTipItem, "")); }

TEST(PluginsTip, ANullTextIsLeftAlone) { EXPECT_FALSE(IsPluginsTip(kTipItem, kNoText)); }

TEST(PluginsTip, AnotherElementWithTheSameTextIsLeftAlone) {
  EXPECT_FALSE(IsPluginsTip(EchoVR::CSymbol64Hash("cardsubtext"), kPluginsTipText));
  EXPECT_FALSE(IsPluginsTip(kTipItem + 1, kPluginsTipText));
  EXPECT_FALSE(IsPluginsTip(0, kPluginsTipText));
}

TEST(PluginsTip, OnlyTheWholeTextMatches) {
  EXPECT_FALSE(IsPluginsTip(kTipItem, "Manage nEVR plugin"));
  EXPECT_FALSE(IsPluginsTip(kTipItem, "Manage nEVR plugins "));
  EXPECT_FALSE(IsPluginsTip(kTipItem, "manage nevr plugins"));
  EXPECT_FALSE(IsPluginsTip(kTipItem, "Manage nEVR plugins - 1 of 3 loaded"));
}

// ---- the caption built once, read on every matching write --------------------------------------------------------------

TEST(PublishedCaption, NothingIsPublishedUntilTheLoaderHasRun) {
  PublishedCaption caption;
  EXPECT_EQ(caption.Read(), "");
}

TEST(PublishedCaption, ReadsBackTheComposedCaption) {
  PublishedCaption caption;
  caption.Publish(kSummary);
  EXPECT_EQ(caption.Read(), Compose(kSummary));
}

TEST(PublishedCaption, ALaterSummaryReplacesTheEarlierOne) {
  PublishedCaption caption;
  caption.Publish("0 of 1 loaded");
  caption.Publish("1 of 1 loaded");
  EXPECT_EQ(caption.Read(), "Manage nEVR plugins - 1 of 1 loaded");
}

TEST(PublishedCaption, AnEmptySummaryPublishesNothingSoTheGamesTipStays) {
  PublishedCaption caption;
  caption.Publish(kSummary);
  caption.Publish("");
  EXPECT_EQ(caption.Read(), "");
}

TEST(PublishedCaption, AConcurrentReaderSeesOneWholeCaptionNeverATornOne) {
  PublishedCaption caption;
  const std::string a = Compose("1 of 1 loaded");
  const std::string b = Compose("0 of 22 loaded, 3 failed");
  caption.Publish("1 of 1 loaded");
  std::atomic<bool> stop{false};
  std::atomic<int> torn{0};
  std::thread reader([&] {
    while (!stop.load()) {
      const std::string seen = caption.Read();
      if (seen != a && seen != b) torn.fetch_add(1);
    }
  });
  for (int i = 0; i < 20000; ++i) caption.Publish(i % 2 == 0 ? "0 of 22 loaded, 3 failed" : "1 of 1 loaded");
  stop.store(true);
  reader.join();
  EXPECT_EQ(torn.load(), 0);
}

// ---- the swap the SetText detour makes ---------------------------------------------------------------------------------
// `original` stands in for the game's CCanvasUICS::SetText: it records what it was given (the text is copied during the call,
// as the game must, since the caption lives only for the call) and returns a value the test can recognise.

struct SetTextCall {
  int calls = 0;
  void* canvas = nullptr;
  uint32_t handle = 0;
  uint64_t item = 0;
  std::string text;
};

constexpr uint64_t kOriginalResult = 0x1234567890abcdefULL;

TEST(PluginsTipSwap, TheGamesTipIsReplacedByTheCaptionAndEverythingElseIsPassedThrough) {
  PublishedCaption published;
  published.Publish(kSummary);
  int canvasObject = 0;
  SetTextCall seen;
  const Swap swap = TrySwap(published, &canvasObject, 7u, kTipItem, kPluginsTipText,
                            [&seen](void* canvas, uint32_t handle, uint64_t item, const char* text) -> uint64_t {
                              ++seen.calls;
                              seen.canvas = canvas;
                              seen.handle = handle;
                              seen.item = item;
                              seen.text = text;
                              return kOriginalResult;
                            });
  EXPECT_TRUE(swap.done);
  EXPECT_EQ(seen.calls, 1);
  EXPECT_EQ(seen.text, Compose(kSummary));
  EXPECT_EQ(seen.canvas, &canvasObject);
  EXPECT_EQ(seen.handle, 7u);
  EXPECT_EQ(seen.item, kTipItem);
  EXPECT_EQ(swap.caption, Compose(kSummary));
}

TEST(PluginsTipSwap, TheReturnValueOfTheGamesSetterIsTheOneHandedBack) {
  PublishedCaption published;
  published.Publish(kSummary);
  const Swap swap = TrySwap(published, nullptr, 1u, kTipItem, kPluginsTipText,
                            [](void*, uint32_t, uint64_t, const char*) -> uint64_t { return kOriginalResult; });
  EXPECT_TRUE(swap.done);
  EXPECT_EQ(swap.result, kOriginalResult);
}

TEST(PluginsTipSwap, AnotherWriteIsNotSwappedAndTheGamesSetterIsNotCalled) {
  PublishedCaption published;
  published.Publish(kSummary);
  int calls = 0;
  auto original = [&calls](void*, uint32_t, uint64_t, const char*) -> uint64_t {
    ++calls;
    return 0;
  };
  for (const char* tip : kOtherTips) EXPECT_FALSE(TrySwap(published, nullptr, 1u, kTipItem, tip, original).done) << tip;
  EXPECT_FALSE(TrySwap(published, nullptr, 1u, kTipItem, "", original).done);
  EXPECT_FALSE(TrySwap(published, nullptr, 1u, kTipItem, kNoText, original).done);
  EXPECT_FALSE(TrySwap(published, nullptr, 1u, kTipItem + 1, kPluginsTipText, original).done);
  EXPECT_EQ(calls, 0);
}

TEST(PluginsTipSwap, TheTipWrittenBeforeACaptionIsPublishedIsLeftToTheGame) {
  PublishedCaption published;
  int calls = 0;
  const Swap swap = TrySwap(published, nullptr, 1u, kTipItem, kPluginsTipText, [&calls](void*, uint32_t, uint64_t, const char*) -> uint64_t {
    ++calls;
    return 0;
  });
  EXPECT_FALSE(swap.done);
  EXPECT_EQ(calls, 0);
}

TEST(PluginsTipSwap, TheSecondHoverWriteIsSwappedAsWell) {
  PublishedCaption published;
  published.Publish(kSummary);
  int calls = 0;
  auto original = [&calls](void*, uint32_t, uint64_t, const char*) -> uint64_t { return ++calls; };
  EXPECT_EQ(TrySwap(published, nullptr, 4u, kTipItem, kPluginsTipText, original).result, 1u);
  EXPECT_EQ(TrySwap(published, nullptr, 6u, kTipItem, kPluginsTipText, original).result, 2u);
}

}  // namespace
