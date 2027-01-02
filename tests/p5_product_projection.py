"""Revert only the enumerated P5 include/diagnostic deltas for frozen tests."""
import json
from pathlib import Path
from manual_towbar_source import without_manual_towbar
from plan_retention_source import without_plan_retention

ROOT = Path(__file__).resolve().parents[1]
PIN = "d88e575e2389f1c071cc455a21ba4704b4309d13"
PROJECTIONS = json.loads(
    (Path(__file__).with_suffix(".json")).read_text(encoding="utf-8"))
CONTRIBUTOR_NOTICE = "\n/* P5 include/diagnostic adaptation by wahltho (2026). */\n"


def without_language_validation(key, source):
    if key not in ("src/bp.c", "src/cfg.cpp") or "lang_pref_from_int(" not in source:
        return source
    for after, before in (
        ("int lang_pref", "lang_pref_t lang_pref"),
        ("lang_pref_from_int(lang_pref)", "lang_pref"),
        ('"lang_pref", &lang_pref', '"lang_pref", (int *) &lang_pref' if key == "src/bp.c"
            else '"lang_pref", (int *)&lang_pref'),
    ):
        assert source.count(after) == 1, (key, after)
        source = source.replace(after, before, 1)
    return source


def reverse_p5(relative_path, source):
    # Historical P5 and pre-P5 comparisons must exclude the subsequent,
    # separately tested manual towbar patch before undoing P5's changes.
    source = without_manual_towbar(relative_path, source)
    path = Path(relative_path)
    if path.is_absolute():
        path = path.relative_to(ROOT)
    key = path.as_posix()
    if key not in PROJECTIONS and not key.startswith("src/"):
        key = "src/" + key
    if key in PROJECTIONS and source.endswith(CONTRIBUTOR_NOTICE):
        source = source[:-len(CONTRIBUTOR_NOTICE)]
    if key == "src/xplane.c":
        # Reverse only the two cache logging changes from 2ff73db.
        start = '    cache_report(_("Checking airport cache"));\n'
        start += '    cache_service = bp_airport_cache_start(bp_xpdir, plugin_binary, cache_force);\n'
        start += '    if (cache_service != NULL) {\n'
        prepared = """        // The first flight loop can arrive much later than synchronous loading.
        const char *prepared = bp_airport_cache_prepared_message(cache_service);
        if (prepared != NULL)
            logMsg(BP_INFO_LOG "Airport cache: %s", prepared);
"""
        poll = "    if (state != BP_CACHE_READY && message != NULL && message[0] != '\\0')\n"
        if start + prepared in source or poll in source:
            if source.count(start + prepared) != 1 or source.count(poll) != 1:
                raise AssertionError(f"{key}: incomplete cache logging projection")
            source = source.replace(start + prepared,
                start.split("\n", 1)[1] + '        cache_report(_("Checking airport cache"));\n', 1)
            source = source.replace(poll, "    if (message != NULL && message[0] != '\\0')\n", 1)
    if key == "src/acf_outline.c" and "read_dimension(" in source:
        # Pin the complete, separately tested ACF change, not just its includes.
        import hashlib
        import subprocess
        assert hashlib.sha256((source + CONTRIBUTOR_NOTICE).encode()).hexdigest() == "8bec336463cc403aede76a046a869369e5399b31223a16c1d112bd7d60b69a4f"
        source = subprocess.check_output(
            ["git", "-C", str(ROOT), "show", "6309a3f:src/acf_outline.c"], text=True
        ).removesuffix(CONTRIBUTOR_NOTICE)
    source = without_language_validation(key, source)
    if key == "src/msg.h" and "lang_pref_from_int(" in source:
        helper = """
static inline lang_pref_t
lang_pref_from_int(int value) {
    return (value >= LANG_PREF_MATCH_REAL && value <= LANG_PREF_MATCH_ENGLISH ?
        (lang_pref_t)value : LANG_PREF_MATCH_REAL);
}
"""
        assert source.count(helper) == 1
        source = source.replace(helper, "", 1)
    for edit in PROJECTIONS.get(key, []):
        if source.count(edit["after"]) != 1:
            raise AssertionError(f"{key}: P5 projection is not an exact unique match")
        source = source.replace(edit["after"], edit["before"], 1)
    return source


def verify():
    import subprocess
    for path in sorted(PROJECTIONS):
        current = (ROOT / path).read_text(encoding="utf-8")
        assert current.endswith(CONTRIBUTOR_NOTICE), path
        # The MinGW writer fix came after the migration, independently of P5.
        reference = "521f3831667febef37a3adff3d4454526e00e2ae" if path == "src/trace.cpp" else PIN
        original = subprocess.check_output(
            ["git", "-C", str(ROOT), "show", f"{reference}:{path}"]
        ).decode("utf-8")
        assert reverse_p5(path, without_plan_retention(path, current)) == original, path
    print(f"P5 mechanical product projection: {len(PROJECTIONS)} files byte-identical")


if __name__ == "__main__":
    verify()
