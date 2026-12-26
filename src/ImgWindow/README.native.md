# Native panel graphics

The plugin links to the existing SDK 4.1.1 baseline and resolves the eight
XPLM 440 functions used by `bp_panel.cpp` at startup. The version and
symbol checks are mandatory. The window struct must include the 440 tail
and explicitly select Panel Graphics. The SDK's OpenGL enum is present
in the vendored declarations only; the plugin never selects it.

- [DynaXPLM](https://github.com/slgoldberg/ImgWindow/tree/d699ff04ca681fd92fd0930dfa5d2565dbbadc34/contrib/DynaXPLM):
  Core, Display and PanelGraphics headers and BSD-3-Clause license.
- [Dear ImGui 1.92.8](https://github.com/ocornut/imgui/tree/v1.92.8):
  core, draw, tables, widgets, stdlib helpers and MIT license. The plugin
  uses the native texture lifecycle, not an OpenGL backend.
- [XPLM SDK 4.4-r2](https://github.com/X-Plane/xpsdk/tree/xpsdk_4.4.0-r2/CHeaders/XPLM):
  reference for the separate ABI test; not distributed or linked.

The renderer transforms global boxels into local, top-left ImGui coordinates.
The simulator receives the unmodified RGBA8 vertex colors, 16-bit indices,
base vertex offsets and local scissors. The planner clips in homogeneous
coordinates before the perspective divide. Camera and picking remain with BPB.

Run `python3 -B tests/run_native_panel_tests.py --sdk44 /path/to/xpsdk-4.4`
from the plugin root. Use `--deps` to select the SDK 4.1.1 dependency root.
On macOS, `--windows-vm "Windows 11" --work ~/dev/BPB` runs the MinGW
executable in Parallels using the shared home directory. These tests compile
only a standalone mock SDK executable. They do not prove product linkage,
simulator input, actual GPU rendering, or performance.
