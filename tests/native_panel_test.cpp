#include "bp_panel.h"
#include "bp_projection.h"
#include "ImgWindow/contrib/DynaXPLM/dyna_XPLMDisplay.h"
#include "ImgWindow/contrib/DynaXPLM/dyna_XPLMPanelGraphics.h"
#include <imgui.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

static const auto window = reinterpret_cast<XPLMWindowID>(0x1234);
static int version = 124419, depth, draws;
static bool fail_upload, fail_window, offset, image_seen;
static const char *missing = "";
static std::set<void *> live;
static void *image;

XPLMDataRef XPLMFindDataRef(const char *name)
{
    assert(!strcmp(name, "sim/version/xplane_internal_version"));
    return &version;
}
int XPLMGetDatai(XPLMDataRef ref) { return *static_cast<int *>(ref); }
void XPLMDebugString(const char *) {}
void XPLMGetWindowGeometry(XPLMWindowID id, int *l, int *t, int *r, int *b)
{
    assert(id == window);
    *l = -200; *t = 500; *r = 600; *b = -100;
}
static XPLMWindowID create(void *raw)
{
    auto *p = static_cast<dyna::XPLMCreateWindow_t_440 *>(raw);
    assert(p->structSize == sizeof(*p) && p->contentType == dyna::xplm_WindowContentTypePanelGraphics);
    assert(p->left == -200 && p->top == 500 && p->refcon == &version);
    return fail_window ? nullptr : window;
}
static void *upload(const unsigned char *pixels, int w, int h)
{
    assert(pixels && w > 0 && h > 0);
    if (fail_upload) return nullptr;
    static uintptr_t id = 0x100000000ULL;
    auto tex = reinterpret_cast<void *>(++id);
    assert(live.insert(tex).second);
    return tex;
}
static void destroy(void *tex) { assert(live.erase(tex) == 1); }
static void push() { assert(depth++ == 0); }
static void pop() { assert(--depth == 0); }
static void translate(float x, float y) { assert(x == -200 && y == 500); }
static void scale(float x, float y) { assert(x == 1 && y == -1); }
static void draw(const dyna::XPLMMesh_t *mesh, int n, const dyna::XPLMDrawCall_t *calls)
{
    assert(depth == 1 && n > 0);
    ++draws;
    for (int i = 0; i < n; ++i) {
        const auto &c = calls[i];
        assert(live.count(c.tex_ref) && c.idx_offset >= 0 && c.element_count > 0);
        assert(c.idx_offset + c.element_count <= mesh->index_count);
        assert(c.scissors[0] == 0 && c.scissors[1] == 0 &&
            c.scissors[2] == 800 && c.scissors[3] == 600);
        offset |= c.vtx_offset > 0;
        for (int j = 0; j < c.element_count; ++j) {
            int k = c.vtx_offset + mesh->indices[c.idx_offset + j];
            assert(k >= 0 && k < mesh->vertex_count);
            const auto *v = mesh->vertices + k * 5;
            assert(isfinite(v[0]) && isfinite(v[1]));
            if (c.tex_ref == image && v[0] == 20 && v[1] == 30)
                image_seen = true;
        }
    }
}
void *XPLMFindSymbol(const char *name)
{
    if (!strcmp(name, missing)) return nullptr;
#define SYMBOL(sym, fn) if (!strcmp(name, #sym)) return reinterpret_cast<void *>(&fn)
    SYMBOL(XPLMCreateWindowEx, create);
    SYMBOL(XPLMCreateTexture, upload);
    SYMBOL(XPLMDestroyTexture, destroy);
    SYMBOL(XPLMTransformPush, push);
    SYMBOL(XPLMTransformPop, pop);
    SYMBOL(XPLMTransformTranslate, translate);
    SYMBOL(XPLMTransformScale, scale);
    SYMBOL(XPLMDrawCalls, draw);
#undef SYMBOL
    return nullptr;
}

static void projection()
{
    bp_projection_t p{{2,0,0,0, 0,1,0,0, 0,0,1,0, 1,0,0,2}, {-200,-100,800,600}};
    bp_screen_point_t a, b, points[10];
    auto center = bp_clip_point(&p, 0,0,0);
    assert(bp_project_point(&p, center, &a) && a.x == 400 && a.y == 200);
    assert(bp_project_line(&p, {-4,0,0,1}, {4,0,0,1}, &a, &b));
    assert(a.x == -200 && b.x == 600);
    assert(bp_project_line(&p, {0,0,-2,1}, {1,0,0,1}, &a, &b) && a.x == 400);
    assert(!bp_project_line(&p, {0,0,0,-1}, {0,0,0,-2}, &a, &b));
    assert(!bp_project_line(&p, {INFINITY,0,0,1}, center, &a, &b));
    const bp_clip_point_t quad[] = {{-2,-2,0,1},{2,-2,0,1},{2,2,0,1},{-2,2,0,1}};
    assert(bp_project_quad(&p, quad, points) == 4);
    for (int i = 0; i < 4; ++i)
        assert((points[i].x == -200 || points[i].x == 600) &&
            (points[i].y == -100 || points[i].y == 500));
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        if (argv[1][0] == 'X') missing = argv[1];
        else version = atoi(argv[1]);
        const int xp = argc > 2 ? atoi(argv[2]) : 12440;
        const bool supported = argc > 2;
        assert((bp_panel_check_host(xp, 440, xplm_Host_XPlane) == nullptr) == supported);
        assert(bp_panel_check_host(xp, 430, xplm_Host_XPlane));
        assert((bp_panel_check_host(xp, 450, xplm_Host_XPlane) == nullptr) == supported);
        return 0;
    }
    assert(bp_panel_check_host(11055, 400, xplm_Host_XPlane));
    assert(bp_panel_check_host(12430, 440, xplm_Host_XPlane));
    assert(bp_panel_check_host(12440, 430, xplm_Host_XPlane));
    assert(bp_panel_check_host(12440, 440, 0));
    assert(!bp_panel_check_host(12440, 440, xplm_Host_XPlane));
    assert(!bp_panel_check_host(12440, 450, xplm_Host_XPlane));
    projection();
    XPLMCreateWindow_t p{};
    p.left = -200; p.top = 500; p.refcon = &version;
    fail_window = true;
    assert(!bp_panel_create_window(&p));
    fail_window = false;
    assert(bp_panel_create_window(&p) == window);
    auto *outer = ImGui::CreateContext();
    for (int cycle = 0; cycle < 2; ++cycle) {
        unsigned char rgba[] = {255,255,255,255};
        image = bp_panel_upload(rgba, 1, 1);
        assert(image && !bp_panel_upload(rgba, 0, 1));
        fail_upload = true;
        int before = draws;
        assert(bp_panel_begin(window) && !bp_panel_begin(window));
        bp_panel_text(0, 20, "test", 0xffffffff);
        bp_panel_end();
        assert(draws == before && live.size() == 1);
        fail_upload = false;
        assert(bp_panel_begin(window));
        bp_panel_image(image, -180, 460, 10, 10);
        bp_panel_hint(-180, 380, 30, "Parking brake");
        bp_panel_triangle(10, 20, 30, 40, 10, 40, 0xff00ff00);
        for (int i = 0; i < 20000; ++i)
            bp_panel_line(0, i % 500, 300, i % 500, 2, 0xffffffff);
        bp_panel_end();
        assert(depth == 0 && draws > before && offset && image_seen);
        assert(ImGui::GetCurrentContext() == outer);
        bp_panel_release(image);
        bp_panel_shutdown();
        bp_panel_shutdown();
        assert(live.empty() && ImGui::GetCurrentContext() == outer);
    }
    ImFontAtlas atlas;
    ImFontConfig config;
    config.Flags |= ImFontFlags_NoLoadError;
    ImGui::SetCurrentContext(nullptr);
    assert(!atlas.AddFontFromFileTTF("missing-test-font.ttf", 17, &config));
    ImGui::SetCurrentContext(outer);
    assert(bp_panel_begin(window));
    bp_panel_hint(-180, 400, 40, "Fallback");
    bp_panel_end();
    auto *font = atlas.AddFontDefault();
    bp_panel_set_fonts(&atlas, font);
    assert(live.empty());
    auto *interactive = ImGui::CreateContext(&atlas);
    ImGui::SetCurrentContext(interactive);
    for (int i = 0; i < 3; ++i) {
        ImGui::GetIO().DisplaySize = ImVec2(800, 600);
        bp_panel_new_frame();
        ImGui::GetBackgroundDrawList()->AddText({20, 20}, 0xffffffff, "Preferences");
        ImGui::Render();
        bp_panel_render(window, ImGui::GetDrawData());
        assert(bp_panel_begin(window));
        assert(bp_panel_hint_width("Waiting") > 20);
        bp_panel_hint(-180, 400, 40, "Waiting");
        bp_panel_end();
        assert(ImGui::GetCurrentContext() == interactive);
    }
    bp_panel_shutdown();
    ImGui::DestroyContext(interactive);
    bp_panel_set_fonts(nullptr, nullptr);
    assert(atlas.RefCount == 0);
    bp_panel_release_atlas(&atlas);
    assert(live.empty());
    ImGui::DestroyContext(outer);
    puts("PASS native panel: projection, clipping, window, texture failure/retry, offsets, reload");
}
