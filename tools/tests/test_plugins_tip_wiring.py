# ADR 0044 recorded reason: a source sensor that extends the existing *_wiring.py pattern (read the source text, mutate a copy, expect the check to fail); it is ported with the units of #2132 that own that pattern.
"""#1857: the PLUGINS tile's tip caption is a summary of the loaded plugins.

The game writes the tile's tip through CCanvasUICS::SetText on every hover, so the rule lives inside the one existing
detour (patch/menu_version_label.cpp), never in a second detour and never in a second filter (SetTextFilter has one
slot, and the combat module's veilnet.cpp holds it). The summary is built once, after the normal LoadPlugins() pass in
boot.cpp, and the hook only reads the published text, so SetText calls that are not the tile's tip (the credits page
sets text every frame) pay one compare and nothing more. The decision and the text are tested by
src/runtime/tests/test_plugins_tip.cpp; these are source sensors for what a unit test cannot see. Each check takes the
text it reads, so a test can hand it a broken copy and see it fail."""
from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOOK = ROOT / "src/runtime/patch/menu_version_label.cpp"
BOOT = ROOT / "src/runtime/lifecycle/boot.cpp"
TIP_HEADER = ROOT / "src/runtime/patch/plugins_tip.h"
SRC = ROOT / "src"
# The one detour on SetText stays one: the version label and the tip caption share it.
EXPECTED_PATCH_DETOURS = 1
# The one file that registers a SetText filter (the single slot): not ours.
FILTER_OWNER = "src/runtime/combat/veilnet.cpp"


def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def hook_problems(hook: str) -> list[str]:
    code = strip_comments(hook)
    problems = []
    if '#include "runtime/patch/plugins_tip.h"' not in code:
        problems.append("the hook does not include patch/plugins_tip.h")
    if code.count("nevr_plugins_tip::IsPluginsTip(") != 1:
        problems.append(f"expected one nevr_plugins_tip::IsPluginsTip call, found {code.count('nevr_plugins_tip::IsPluginsTip(')}")
    if "if (nevr_plugins_tip::IsPluginsTip(item, text)) {" not in code:
        problems.append("the swap branch's condition is not exactly nevr_plugins_tip::IsPluginsTip(item, text)")
    if code.count("nevr_plugins_tip::TrySwap(g_pluginsCaption, canvas, handle, item, text, g_originalSetText)") != 1:
        problems.append("the swap is not one TrySwap of the published g_pluginsCaption through the game's own setter g_originalSetText")
    if "return swap.result;" not in code:
        problems.append("the hook does not return what the game's setter returned")
    if not re.search(r'Log\(\s*EchoVR::LogLevel::Debug,\s*"\[NEVR\.PLUGINMGR\] tip caption set', code):
        problems.append("the swap is not logged at Debug under [NEVR.PLUGINMGR]")
    if not re.search(r'Log\(\s*EchoVR::LogLevel::Info,\s*"\[NEVR\.PLUGINMGR\] tile summary', code):
        problems.append("the published summary is not logged once at Info under [NEVR.PLUGINMGR]")
    tip = code.find("nevr_plugins_tip::IsPluginsTip(")
    lobby = code.find("item != kLobbyVersionItem")
    if tip == -1 or lobby == -1 or tip > lobby:
        problems.append("the tip decision does not come before the lobby version item's early return")
    # No work on the hot path beyond the compare: the rows and the summary are built at publish time, not per write.
    for forbidden in ("BuildRows(", "GetPluginReport(", "CardText("):
        if forbidden in code:
            problems.append(f"the hook calls {forbidden} (built per write, not once after LoadPlugins)")
    if code.count("PatchDetour(") != EXPECTED_PATCH_DETOURS:
        problems.append("the hook no longer has exactly one PatchDetour call, on CCanvasUICS::SetText")
    if code.count("g_filter.store(") != 1:
        problems.append("the hook stores a SetText filter other than SetTextFilter's own")
    return problems


def header_problems(header: str) -> list[str]:
    """The swap itself (patch/plugins_tip.h TrySwap): the published caption is what the game's setter is given."""
    code = strip_comments(header)
    problems = []
    if code.count("published.Read()") != 1:
        problems.append("TrySwap does not read the published caption once")
    if "original(canvas, handle, item, swap.caption.c_str())" not in code:
        problems.append("TrySwap does not call the game's setter with the caption and the canvas, handle and item it was given")
    if "swap.result = original(" not in code:
        problems.append("TrySwap does not keep the game's return value")
    if "if (!IsPluginsTip(item, text)) return swap;" not in code:
        problems.append("TrySwap does not leave every other write to the caller")
    return problems


def boot_problems(boot: str) -> list[str]:
    code = strip_comments(boot)
    problems = []
    publish = re.findall(r"nevr_menu_version_label::PublishPluginsSummary\(([^;]*)\);", code)
    if len(publish) != 1:
        return [f"expected one nevr_menu_version_label::PublishPluginsSummary call in boot.cpp, found {len(publish)}"]
    if not re.fullmatch(r"\s*nevr_pluginmgr::CardText\(\s*nevr_pluginmgr::BuildRows\(\s*GetPluginReport\(\)\s*\)\s*\)\s*", publish[0]):
        problems.append("the summary is not nevr_pluginmgr::CardText(BuildRows(GetPluginReport()))")
    normal_pass = code.find("LoadPlugins();")
    at = code.find("nevr_menu_version_label::PublishPluginsSummary(")
    if normal_pass == -1 or at < normal_pass:
        problems.append("the summary is not built after the normal LoadPlugins() pass")
    if not re.search(r"if \(g_isServer == FALSE\) \{\s*nevr_menu_version_label::PublishPluginsSummary\(", code):
        problems.append("the summary is not published for a client only (a dedicated server draws no menu)")
    return problems


def filter_registrars(root: Path) -> list[str]:
    """Every file under src/ outside the hook that calls SetTextFilter with a real filter."""
    found = []
    for path in sorted(root.rglob("*.cpp")):
        rel = path.relative_to(ROOT).as_posix()
        if rel == "src/runtime/patch/menu_version_label.cpp" or "/tests/" in rel:
            continue
        if re.search(r"SetTextFilter\(\s*(?!nullptr)[^)\s]", strip_comments(path.read_text(errors="replace"))):
            found.append(rel)
    return found


class PluginsTipWiringTest(unittest.TestCase):
    def test_the_rule_is_inside_the_one_detour(self):
        self.assertEqual(hook_problems(HOOK.read_text()), [])

    def test_the_swap_gives_the_game_the_published_caption(self):
        self.assertEqual(header_problems(TIP_HEADER.read_text()), [])

    def test_the_summary_is_built_once_after_the_normal_load(self):
        self.assertEqual(boot_problems(BOOT.read_text()), [])

    def test_no_second_filter_is_registered_for_the_tip(self):
        self.assertEqual(filter_registrars(SRC), [FILTER_OWNER])

    def test_check_fails_without_the_decision(self):
        text = HOOK.read_text().replace("nevr_plugins_tip::IsPluginsTip(", "nevr_plugins_tip::IsNothing(")
        self.assertNotEqual(hook_problems(text), [])

    def test_check_fails_when_the_caption_is_not_the_one_written(self):
        text = TIP_HEADER.read_text().replace("original(canvas, handle, item, swap.caption.c_str())", "original(canvas, handle, item, text)")
        self.assertNotEqual(header_problems(text), [])

    def test_check_fails_when_the_hook_drops_the_games_return_value(self):
        text = HOOK.read_text().replace("return swap.result;", "return 0;")
        self.assertNotEqual(hook_problems(text), [])

    def test_check_fails_when_the_swap_is_logged_above_debug(self):
        text = HOOK.read_text().replace(
            'Log(EchoVR::LogLevel::Debug, "[NEVR.PLUGINMGR] tip caption set', 'Log(EchoVR::LogLevel::Info, "[NEVR.PLUGINMGR] tip caption set'
        )
        self.assertNotEqual(hook_problems(text), [])

    def test_check_fails_when_the_swap_branch_can_never_run(self):
        text = HOOK.read_text().replace(
            "if (nevr_plugins_tip::IsPluginsTip(item, text)) {", "if (false && nevr_plugins_tip::IsPluginsTip(item, text)) {"
        )
        self.assertNotEqual(hook_problems(text), [])

    def test_check_fails_when_the_summary_is_built_per_write(self):
        text = HOOK.read_text().replace(
            "nevr_plugins_tip::TrySwap(", "nevr_pluginmgr::CardText(nevr_pluginmgr::BuildRows(GetPluginReport())); nevr_plugins_tip::TrySwap("
        )
        self.assertNotEqual(hook_problems(text), [])

    def test_check_fails_when_the_hook_stores_a_second_filter(self):
        text = HOOK.read_text().replace("g_hooked = true;", "g_hooked = true;\n    g_filter.store(nullptr);")
        self.assertNotEqual(hook_problems(text), [])

    def test_check_fails_when_the_summary_is_built_before_the_normal_load(self):
        text = BOOT.read_text().replace("  LoadPlugins();\n", "  LoadPlugins(PluginPhase::Early);\n", 1)
        self.assertNotEqual(boot_problems(text), [])

    def test_check_fails_when_the_summary_is_published_on_a_server_too(self):
        text = BOOT.read_text().replace(
            "if (g_isServer == FALSE) {\n    nevr_menu_version_label", "if (true) {\n    nevr_menu_version_label"
        )
        self.assertNotEqual(boot_problems(text), [])

    def test_check_fails_when_the_summary_is_not_from_the_loaders_report(self):
        text = BOOT.read_text().replace("GetPluginReport()", "std::vector<PluginManifestEntry>()")
        self.assertNotEqual(boot_problems(text), [])


if __name__ == "__main__":
    unittest.main()
