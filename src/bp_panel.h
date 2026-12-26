/* BPB native panel graphics. C callers retain their own window/input state. */
#ifndef BP_PANEL_H
#define BP_PANEL_H

#include <XPLMDisplay.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BP_PANEL_MIN_XP 12440
#define BP_PANEL_MIN_XP_TEXT "12.4.4"

const char *bp_panel_check_host(int xp, int sdk, int host);
XPLMWindowID bp_panel_create_window(const XPLMCreateWindow_t *params);
void bp_panel_shutdown(void);

typedef void *bp_panel_texture_t;
bp_panel_texture_t bp_panel_upload(const uint8_t *rgba, int width, int height);
void bp_panel_release(bp_panel_texture_t texture);

/* Only inside a panel draw callback. Coordinates are global boxels. */
int bp_panel_begin(XPLMWindowID window);
void bp_panel_end(void);
void bp_panel_image(bp_panel_texture_t texture, float x, float y, float w, float h);
void bp_panel_rect(float x, float y, float w, float h, uint32_t color);
void bp_panel_line(float x0, float y0, float x1, float y1, float width, uint32_t color);
void bp_panel_triangle(float x0, float y0, float x1, float y1, float x2, float y2,
    uint32_t color);
void bp_panel_text(float x, float baseline, const char *text, uint32_t color);
int bp_panel_hint_width(const char *text);
void bp_panel_hint(float x, float y, float height, const char *text);
uint32_t bp_panel_color(float r, float g, float b, float a);

#ifdef __cplusplus
}
struct ImDrawData;
struct ImFontAtlas;
struct ImFont;
void bp_panel_set_fonts(ImFontAtlas *atlas, ImFont *font);
void bp_panel_new_frame();
void bp_panel_render(XPLMWindowID window, ImDrawData *data);
void bp_panel_release_atlas(ImFontAtlas *atlas);
#endif
#endif
