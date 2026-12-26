#include "bp_panel.h"
#include "ImgWindow/contrib/DynaXPLM/dyna_XPLMDisplay.h"
#include "ImgWindow/contrib/DynaXPLM/dyna_XPLMPanelGraphics.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <cmath>
#include <XPLMUtilities.h>
#include <algorithm>
#include <cstddef>
#include <vector>

static_assert(sizeof(ImDrawVert) == 20 && offsetof(ImDrawVert, uv) == 8 &&
    offsetof(ImDrawVert, col) == 16 && sizeof(ImDrawIdx) == 2);
static_assert(sizeof(ImTextureID) >= sizeof(void *));

namespace {
ImFontAtlas *shared_atlas;
ImFont *hint_font;
int atlas_frame;
ImGuiContext *passive;
ImGuiContext *previous;
ImDrawList *canvas;
XPLMWindowID active_window;
int origin_x, origin_top;
std::vector<dyna::XPLMDrawCall_t> calls;

ImVec2 local(float x, float y)
{
    return ImVec2(x - origin_x, origin_top - y);
}

void release_texture(ImTextureData *tex)
{
    if (tex->GetTexID() != ImTextureID_Invalid)
        bp_panel_release(reinterpret_cast<void *>(tex->GetTexID()));
    tex->SetTexID(ImTextureID_Invalid);
    tex->SetStatus(ImTextureStatus_Destroyed);
}

void update_texture(ImTextureData *tex)
{
    if (tex->Status == ImTextureStatus_WantDestroy) {
        release_texture(tex);
        return;
    }
    if (tex->Status != ImTextureStatus_WantCreate &&
        tex->Status != ImTextureStatus_WantUpdates)
        return;
    if (tex->Format != ImTextureFormat_RGBA32 || !tex->Pixels)
        return;
    // The panel API has no subrectangle update. Keep the old image on failure.
    auto next = bp_panel_upload(tex->Pixels, tex->Width, tex->Height);
    if (!next)
        return;
    auto old = reinterpret_cast<void *>(tex->GetTexID());
    tex->SetTexID(reinterpret_cast<ImTextureID>(next));
    tex->SetStatus(ImTextureStatus_OK);
    bp_panel_release(old);
}
}

const char *bp_panel_check_host(int xp, int sdk, int host)
{
    if (host != xplm_Host_XPlane || xp < BP_PANEL_MIN_XP || sdk < 440)
        return "requires X-Plane " BP_PANEL_MIN_XP_TEXT " or newer and XPLM 440 or newer";
    const int internal = dyna::XPlaneInternalVersion();
    // The verified 12.4.4r2 build is a floor, not a whitelist. Reject
    // missing version data and earlier builds with an incompatible ABI.
    if (internal < 124419)
        return "requires X-Plane 12.4.4r2 (124419) or newer";
    if (!dyna::Has_XPLMCreateWindowEx() || !dyna::Has_XPLMCreateTexture() ||
        !dyna::Has_XPLMDestroyTexture() || !dyna::Has_XPLMDrawCalls() ||
        !dyna::Has_XPLMTransformPush() || !dyna::Has_XPLMTransformPop() ||
        !dyna::Has_XPLMTransformTranslate() || !dyna::Has_XPLMTransformScale())
        return "incomplete XPLM Panel Graphics API";
    return nullptr;
}

XPLMWindowID bp_panel_create_window(const XPLMCreateWindow_t *p)
{
    dyna::XPLMCreateWindow_t_440 native{};
    native.structSize = sizeof(native);
    native.left = p->left;
    native.top = p->top;
    native.right = p->right;
    native.bottom = p->bottom;
    native.visible = p->visible;
    native.drawWindowFunc = p->drawWindowFunc;
    native.handleMouseClickFunc = p->handleMouseClickFunc;
    native.handleKeyFunc = p->handleKeyFunc;
    native.handleCursorFunc = p->handleCursorFunc;
    native.handleMouseWheelFunc = p->handleMouseWheelFunc;
    native.refcon = p->refcon;
    native.decorateAsFloatingWindow = p->decorateAsFloatingWindow;
    native.layer = p->layer;
    native.handleRightClickFunc = p->handleRightClickFunc;
    native.contentType = dyna::xplm_WindowContentTypePanelGraphics;
    auto window = dyna::XPLMCreateWindowEx(&native);
    if (!window)
        XPLMDebugString("BPB: could not create native panel window\n");
    return window;
}

bp_panel_texture_t bp_panel_upload(const uint8_t *rgba, int width, int height)
{
    if (!rgba || width <= 0 || height <= 0)
        return nullptr;
    auto texture = dyna::XPLMCreateTexture(rgba, width, height);
    if (!texture)
        XPLMDebugString("BPB: could not upload panel texture\n");
    return texture;
}

void bp_panel_release(bp_panel_texture_t texture)
{
    if (texture)
        dyna::XPLMDestroyTexture(texture);
}

void bp_panel_release_atlas(ImFontAtlas *atlas)
{
    for (auto *texture : atlas->TexList)
        release_texture(texture);
}

void bp_panel_set_fonts(ImFontAtlas *atlas, ImFont *font)
{
    // A previous font load may have failed, leaving a private fallback atlas.
    if (shared_atlas != atlas && passive)
        bp_panel_shutdown();
    // ImGui 1.92 deletes an atlas when its last reference disappears.
    // Keep an owner reference across gaps between windows.
    if (shared_atlas)
        --shared_atlas->RefCount;
    shared_atlas = atlas;
    if (shared_atlas)
        ++shared_atlas->RefCount;
    hint_font = font;
    atlas_frame = 0;
}

void bp_panel_new_frame()
{
    auto &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures |
        ImGuiBackendFlags_RendererHasVtxOffset;
    // ImGui only advances its own atlas. All external users share this counter.
    if (shared_atlas && io.Fonts == shared_atlas)
        ImFontAtlasUpdateNewFrame(shared_atlas, ++atlas_frame, true);
    ImGui::NewFrame();
}

void bp_panel_render(XPLMWindowID window, ImDrawData *data)
{
    if (!window || !data)
        return;
    if (data->Textures) {
        for (auto *texture : *data->Textures)
            update_texture(texture);
    }
    if (!data->CmdListsCount)
        return;
    int left, top, right, bottom;
    XPLMGetWindowGeometry(window, &left, &top, &right, &bottom);
    dyna::XPLMTransformPush();
    dyna::XPLMTransformTranslate(left, top);
    dyna::XPLMTransformScale(1, -1);
    for (const auto *list : data->CmdLists) {
        const dyna::XPLMMesh_t mesh{list->VtxBuffer.Size,
            reinterpret_cast<const float *>(list->VtxBuffer.Data),
            list->IdxBuffer.Size, list->IdxBuffer.Data};
        calls.clear();
        for (const auto &cmd : list->CmdBuffer) {
            if (cmd.UserCallback || !cmd.ElemCount)
                continue;
            if (cmd.TexRef._TexData && cmd.TexRef._TexData->Status != ImTextureStatus_OK)
                continue;
            const auto tex = cmd.TexRef.GetTexID();
            const auto &clip = cmd.ClipRect;
            if (tex == ImTextureID_Invalid || clip.x >= clip.z || clip.y >= clip.w)
                continue;
            calls.push_back({reinterpret_cast<void *>(tex),
                {clip.x, clip.y, clip.z, clip.w}, int(cmd.IdxOffset),
                int(cmd.ElemCount), int(cmd.VtxOffset)});
        }
        if (!calls.empty())
            dyna::XPLMDrawCalls(&mesh, int(calls.size()), calls.data());
    }
    dyna::XPLMTransformPop();
}

int bp_panel_begin(XPLMWindowID window)
{
    if (!window || canvas)
        return 0;
    int right, bottom;
    XPLMGetWindowGeometry(window, &origin_x, &origin_top, &right, &bottom);
    if (right <= origin_x || origin_top <= bottom)
        return 0;
    active_window = window;
    previous = ImGui::GetCurrentContext();
    if (!passive)
        passive = ImGui::CreateContext(shared_atlas);
    ImGui::SetCurrentContext(passive);
    auto &io = ImGui::GetIO();
    io.FontDefault = hint_font;
    io.DisplaySize = ImVec2(right - origin_x, origin_top - bottom);
    bp_panel_new_frame();
    canvas = ImGui::GetBackgroundDrawList();
    return 1;
}

void bp_panel_end(void)
{
    if (!canvas)
        return;
    ImGui::Render();
    bp_panel_render(active_window, ImGui::GetDrawData());
    canvas = nullptr;
    active_window = nullptr;
    ImGui::SetCurrentContext(previous);
    previous = nullptr;
}

void bp_panel_shutdown(void)
{
    if (passive) {
        auto *saved = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(passive);
        if (!shared_atlas)
            bp_panel_release_atlas(ImGui::GetIO().Fonts);
        ImGui::DestroyContext(passive);
        if (saved != passive)
            ImGui::SetCurrentContext(saved);
        passive = nullptr;
    }
    std::vector<dyna::XPLMDrawCall_t>().swap(calls);
}

void bp_panel_image(bp_panel_texture_t tex, float x, float y, float w, float h)
{
    if (canvas && tex)
        canvas->AddImage(reinterpret_cast<ImTextureID>(tex), local(x, y + h),
            local(x + w, y));
}

void bp_panel_rect(float x, float y, float w, float h, uint32_t color)
{
    if (canvas)
        canvas->AddRectFilled(local(x, y + h), local(x + w, y), color);
}

void bp_panel_line(float x0, float y0, float x1, float y1, float width, uint32_t color)
{
    if (canvas)
        canvas->AddLine(local(x0, y0), local(x1, y1), color, width);
}

void bp_panel_triangle(float x0, float y0, float x1, float y1, float x2, float y2,
    uint32_t color)
{
    if (canvas)
        canvas->AddTriangleFilled(local(x0, y0), local(x1, y1), local(x2, y2), color);
}

uint32_t bp_panel_color(float r, float g, float b, float a)
{
    return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, a));
}

void bp_panel_text(float x, float baseline, const char *text, uint32_t color)
{
    if (canvas && text)
        canvas->AddText(local(x, baseline + ImGui::GetFontSize()), color, text);
}

int bp_panel_hint_width(const char *text)
{
    return int(std::ceil(ImGui::CalcTextSize(text).x)) + 20;
}

void bp_panel_hint(float x, float y, float height, const char *text)
{
    if (!canvas || !text)
        return;
    const auto size = ImGui::CalcTextSize(text);
    bp_panel_rect(x, y, bp_panel_hint_width(text), height, IM_COL32(0, 0, 0, 175));
    bp_panel_text(x + 10, y + (height - size.y) * 0.5f, text, IM_COL32_WHITE);
}
