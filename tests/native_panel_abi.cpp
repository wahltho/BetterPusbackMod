// Compile against Laminar's 4.4 headers, never link against the SDK here.
#include <XPLMPanelGraphics.h>
#include "ImgWindow/contrib/DynaXPLM/dyna_XPLMDisplay.h"
#include "ImgWindow/contrib/DynaXPLM/dyna_XPLMPanelGraphics.h"
#include <cstddef>
#include <type_traits>

using Window = dyna::XPLMCreateWindow_t_440;
using Call = dyna::XPLMDrawCall_t;
using Mesh = dyna::XPLMMesh_t;
static_assert(sizeof(Window) == sizeof(XPLMCreateWindow_t));
static_assert(sizeof(Call) == sizeof(XPLMDrawCall_t));
static_assert(sizeof(Mesh) == sizeof(XPLMMesh_t));
static_assert(int(dyna::xplm_WindowContentTypePanelGraphics) ==
    int(xplm_WindowContentTypePanelGraphics));
#define FIELD(a,b,f) static_assert(offsetof(a,f) == offsetof(b,f) && \
    sizeof(a::f) == sizeof(b::f))
#define WIN(f) FIELD(Window,XPLMCreateWindow_t,f)
WIN(structSize); WIN(left); WIN(top); WIN(right); WIN(bottom); WIN(visible);
WIN(drawWindowFunc); WIN(handleMouseClickFunc); WIN(handleKeyFunc); WIN(handleCursorFunc);
WIN(handleMouseWheelFunc); WIN(refcon); WIN(decorateAsFloatingWindow); WIN(layer);
WIN(handleRightClickFunc); WIN(contentType); WIN(browserLoadFinishedFunc); WIN(browserLoadErrorFunc);
FIELD(Call,XPLMDrawCall_t,tex_ref); FIELD(Call,XPLMDrawCall_t,scissors);
FIELD(Call,XPLMDrawCall_t,idx_offset); FIELD(Call,XPLMDrawCall_t,element_count);
FIELD(Call,XPLMDrawCall_t,vtx_offset);
FIELD(Mesh,XPLMMesh_t,vertex_count); FIELD(Mesh,XPLMMesh_t,vertices);
FIELD(Mesh,XPLMMesh_t,index_count); FIELD(Mesh,XPLMMesh_t,indices);
#define FUNCTION(f) static_assert(std::is_same_v<decltype(&f), dyna::f##_f>)
FUNCTION(XPLMCreateTexture); FUNCTION(XPLMDestroyTexture);
FUNCTION(XPLMTransformPush); FUNCTION(XPLMTransformPop);
FUNCTION(XPLMTransformTranslate); FUNCTION(XPLMTransformScale);
static_assert(std::is_same_v<decltype(&XPLMDrawCalls),
    void (*)(const XPLMMesh_t *, int, const XPLMDrawCall_t *)>);
static_assert(std::is_same_v<decltype(&XPLMCreateWindowEx),
    XPLMWindowID (*)(XPLMCreateWindow_t *)>);
