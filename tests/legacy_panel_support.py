"""P4 comparisons only: keep the removed GL and XPWidgets adapters out of BPB."""
from pathlib import Path
import subprocess
from native_panel_source import PIN, ROOT


def historical_graphics(work):
    base = Path(work) / "legacy"
    support = base / "src/support"
    fixtures = base / "tests"
    support.mkdir(parents=True)
    fixtures.mkdir()
    for name in ("glew.c", "glew.h", "widget.c", "widget.h"):
        (support / name).write_bytes(subprocess.check_output(
            ["git", "show", f"{PIN}:src/support/{name}"], cwd=ROOT))
    (support / "audio.h").write_bytes((ROOT / "src/support/audio.h").read_bytes())
    for name in ("support_glew.c", "support_audio_graphics.c"):
        (fixtures / name).write_bytes((ROOT / "tests" / name).read_bytes())
    return support, fixtures
