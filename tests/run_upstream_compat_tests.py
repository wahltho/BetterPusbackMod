#!/usr/bin/env python3
"""Exercise the selectively imported UI preferences and language matching."""

import os
from pathlib import Path
import re
import subprocess
import tempfile


def function(source, name):
    match = re.search(r"^static\s+void\s+" + re.escape(name)
                      + r"\([^)]*\)\s*\{", source, re.M)
    assert match, name
    depth = 1
    for token in re.finditer(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\{|\}',
                             source[match.end():], re.S):
        if token[0] == "{":
            depth += 1
        elif token[0] == "}":
            depth -= 1
            if not depth:
                return source[match.start():match.end() + token.end()]
    raise AssertionError(name)


repo = Path(__file__).resolve().parent.parent
ui = (repo / "src/ground_ops_ui.cpp").read_text()
messages = (repo / "src/msg.c").read_text()
startup = re.search(r"case UiAction::RestoreStartupPresentation:(.*?)break;",
                    ui, re.S).group(1)
language_switch = messages[messages.index("switch (lang_pref)"):
                           messages.index("\n    for (int i = 0; i < MAX_MATCHES;")]

fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include "ground_ops_window_state.h"
typedef bool bool_t;
constexpr bool B_FALSE = false, B_TRUE = true;
static int bp_conf, preferred_monitor;
static bool captions_enabled, auto_expand_for_actions, have_float_rect, have_os_rect;
static ground_ops_auto_expand_state_t auto_expand_state;
static ground_ops_presentation_t presentation, last_visible_presentation;
static ground_ops_window_mode_t window_mode;
static ground_ops_rect_t float_rect, os_rect;
struct ExpansionOrigin { bool valid; ground_ops_rect_t compact, expanded; };
struct CompactRest {
    bool valid; int mode, monitor, side; ground_ops_rect_t offset;
};
static ExpansionOrigin expansion_origin[2];
static CompactRest compact_rest[64];
static std::map<std::string, int> config;
static bool conf_get_i(int, const char *key, int *out)
{
    auto it = config.find(key);
    if (it == config.end()) return false;
    *out = it->second;
    return true;
}
static bool conf_get_b(int c, const char *key, bool *out)
{
    int value;
    if (!conf_get_i(c, key, &value)) return false;
    *out = value != 0;
    return true;
}
static bool load_rect(const char *, const char *, const char *, const char *,
    ground_ops_rect_t *) { return false; }
static int windows_created;
static ground_ops_presentation_t created_presentation;
static bool create_window(ground_ops_presentation_t mode)
{
    windows_created++;
    created_presentation = mode;
    return true;
}
#include "ui_preferences.inc"
static void restore_startup()
{
    // The production startup action body, extracted without its switch label.
#include "startup_action.inc"
}

enum lang_pref_t { LANG_PREF_MATCH_REAL, LANG_PREF_NATIVE, LANG_PREF_MATCH_ENGLISH };
#define CTASSERT(value) static_assert(value, #value)
#define VERIFY3U(a, op, b) assert((a) op (b))
static void copy_string(char *out, const char *in, size_t size)
{ std::snprintf(out, size, "%s", in); }
#define strlcpy copy_string
static void language_matches(const char *my_lang, const char *cc,
    const char *arpt_lang, lang_pref_t lang_pref, char match_set[4][8])
{
    enum { MAX_MATCHES = 4 };
    char base_lang[3];
    std::memset(match_set, 0, MAX_MATCHES * sizeof(*match_set));
#include "language_switch.inc"
}

int main()
{
    config.clear();
    load_preferences();
    assert(presentation == GROUND_OPS_PRESENTATION_ORB);
    restore_startup();
    assert(windows_created == 1 && created_presentation == presentation);
    const int saved_values[] = {-1, 0, 1, 2, 99};
    for (int saved : saved_values) {
        for (int last : saved_values) {
            config = {{"ground_ops_presentation", saved},
                {"ground_ops_last_visible_presentation", last}};
            load_preferences();
            int expected = (saved >= 0 && saved <= 2) ? saved :
                ((last == 1 || last == 2) ? last : 2);
            assert(presentation == expected);
            assert(last_visible_presentation == 1 || last_visible_presentation == 2);
            if (last == 1 || last == 2) assert(last_visible_presentation == last);
            windows_created = 0;
            restore_startup();
            assert(windows_created == (expected == 0 ? 0 : 1));
            if (windows_created) assert(created_presentation == expected);
        }
    }
    config = {{"ground_ops_presentation", 0},
        {"ground_ops_last_visible_presentation", 2}, {"ground_ops_ui_size", 2},
        {"ground_ops_window_mode", 1}, {"ground_ops_auto_expand_actions", 1}};
    load_preferences();
    assert(presentation == GROUND_OPS_PRESENTATION_HIDDEN);
    assert(last_visible_presentation == GROUND_OPS_PRESENTATION_PANEL);
    assert(ground_ops_ui_size_get() == GROUND_OPS_UI_SIZE_EXTRA_LARGE);
    assert(window_mode == GROUND_OPS_WINDOW_POPOUT && auto_expand_for_actions);

    char matches[4][8];
    language_matches("zh_CN", "CN", "zh", LANG_PREF_MATCH_REAL, matches);
    assert(!std::strcmp(matches[0], "zh_CN") && !std::strcmp(matches[1], "zh"));
    language_matches("pt_BR", "BR", "pt", LANG_PREF_MATCH_REAL, matches);
    assert(!std::strcmp(matches[0], "pt_BR") && !std::strcmp(matches[1], "pt"));
    language_matches("de", "DE", "de", LANG_PREF_MATCH_REAL, matches);
    assert(!std::strcmp(matches[0], "de_DE") && !std::strcmp(matches[1], "de"));
    language_matches("zh_CN", "US", "en", LANG_PREF_MATCH_REAL, matches);
    assert(!std::strcmp(matches[0], "zh_US") && !matches[1][0]);
    assert(!std::strcmp(matches[2], "en_US") && !std::strcmp(matches[3], "en-en"));
    language_matches("zh_CN", "US", "en", LANG_PREF_NATIVE, matches);
    assert(!std::strcmp(matches[0], "zh_CN"));
    language_matches("de", "GB", "en", LANG_PREF_MATCH_ENGLISH, matches);
    assert(!std::strcmp(matches[0], "en_GB") && !std::strcmp(matches[1], "en-en"));
    puts("Upstream UI restore and regional language compatibility: all cases passed");
}
'''

with tempfile.TemporaryDirectory(prefix="bpb-upstream-compat-") as temp:
    temp = Path(temp)
    (temp / "ui_preferences.inc").write_text(function(ui, "load_preferences"))
    (temp / "startup_action.inc").write_text(startup)
    (temp / "language_switch.inc").write_text(language_switch)
    (temp / "fixture.cpp").write_text(fixture)
    subprocess.run([os.environ.get("CC", "cc"), "-std=c99", "-Wall", "-Wextra",
                    "-Werror", f"-I{repo / 'src'}", "-c",
                    str(repo / "src/ground_ops_window_state.c"),
                    "-o", str(temp / "window_state.o")], check=True)
    binary = temp / "compat-test"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++11", "-Wall", "-Wextra",
                    "-Werror", f"-I{repo / 'src'}", f"-I{temp}",
                    str(temp / "fixture.cpp"), str(temp / "window_state.o"),
                    "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

# Exercise icon enumeration without creating a package or copying any files.
release = (repo / "build_release").read_text()
icons = release[release.index("function install_icon_files()"):
                release.index("function install_tug_files()")]
stub = 'install_xtra_file() { test -f "$1" || return 1; printf "%s\\n" "$1"; }\n'
paths = subprocess.check_output(["bash", "-e", "-c", stub + icons
                                 + "\ninstall_icon_files"], cwd=repo, text=True)
assert len([p for p in paths.splitlines() if p.startswith("data/icons/zh_CN/")]) == 9
filenames = re.findall(r'\.filename = "([^"]+)"', messages)
for filename in filenames:
    assert (repo / "data/msgs/zh_CN" / filename).is_file(), filename
print("Simplified Chinese icon enumeration and complete voice set: passed")
