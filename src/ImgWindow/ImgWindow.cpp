/*
 * ImgWindow.cpp
 *
 * Integration for dear imgui into X-Plane.
 *
 * Copyright (C) 2018,2020, Christopher Collins
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
*/

#include "ImgWindow.h"

#include <XPLMDataAccess.h>
#include <XPLMDisplay.h>
#include "bp_panel.h"
#include <cfloat>
#include <cmath>

// size of "frame" around a resizable window, by which its size can be changed
constexpr int WND_RESIZE_LEFT_WIDTH     = 15;
constexpr int WND_RESIZE_TOP_WIDTH      =  5;
constexpr int WND_RESIZE_RIGHT_WIDTH    = 15;
constexpr int WND_RESIZE_BOTTOM_WIDTH   = 15;

static XPLMDataRef		gVrEnabledRef			= nullptr;
static XPLMDataRef		gFrameRatePeriodRef     = nullptr;

std::shared_ptr<ImgFontAtlas> ImgWindow::sFontAtlas;
std::shared_ptr<ImFont> ImgWindow::fontDefault;
ImFont* ImgWindow::fontChinese = nullptr;

ImgWindow::ImgWindow(
	int left,
	int top,
	int right,
	int bottom,
	XPLMWindowDecoration decoration,
	XPLMWindowLayer layer) :
    mFirstRender(true),
    mFontAtlas(sFontAtlas),
	mPreferredLayer(layer),
    bHandleWndResize(xplm_WindowDecorationSelfDecoratedResizable == decoration)
{
    ImFontAtlas *iFontAtlas = nullptr;
    if (mFontAtlas) {
        iFontAtlas = mFontAtlas->getAtlas();
    }
	mImGuiContext = ImGui::CreateContext(iFontAtlas);
	ImGui::SetCurrentContext(mImGuiContext);
	auto &io = ImGui::GetIO();

	static bool first_init=false;
	if (!first_init) {
		gVrEnabledRef = XPLMFindDataRef("sim/graphics/VR/enabled");
        gFrameRatePeriodRef = XPLMFindDataRef("sim/operation/misc/frame_rate_period");
		first_init=true;
	}

    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures |
        ImGuiBackendFlags_RendererHasVtxOffset;
	auto &style = ImGui::GetStyle();
	style.WindowRounding = 0;

	// disable OSX-like keyboard behaviours always - we don't have the keymapping for it.
	io.ConfigMacOSXBehaviors = false;

	// try to inhibit a few resize/move behaviours that won't play nice with our window control.
	io.ConfigWindowsResizeFromEdges = false;
	io.ConfigWindowsMoveFromTitleBarOnly = true;

	XPLMCreateWindow_t	windowParams = {
		sizeof(windowParams),
		left,
		top,
		right,
		bottom,
		0,
		DrawWindowCB,
		HandleMouseClickCB,
		HandleKeyFuncCB,
		HandleCursorFuncCB,
		HandleMouseWheelFuncCB,
		reinterpret_cast<void*>(this),
		decoration,
		layer,
		HandleRightClickFuncCB,
	};
	mWindowID = bp_panel_create_window(&windowParams);
}

ImgWindow::~ImgWindow()
{
	ImGui::SetCurrentContext(mImGuiContext);
    if (!mFontAtlas)
        bp_panel_release_atlas(ImGui::GetIO().Fonts);
    if (mWindowID)
        XPLMDestroyWindow(mWindowID);
    ImGui::DestroyContext(mImGuiContext);
}

void
ImgWindow::GetCurrentWindowGeometry (int& left, int& top, int& right, int& bottom) const
{
    if (IsPoppedOut())
        GetWindowGeometryOS(left, top, right, bottom);
    else if (IsInVR()) {
        left = bottom = 0;
        GetWindowGeometryVR(right, top);
    } else {
        GetWindowGeometry(left, top, right, bottom);
    }
}

void
ImgWindow::SetWindowResizingLimits (int minW, int minH, int maxW, int maxH)
{
    minWidth  = minW;
    minHeight = minH;
    maxWidth  = maxW;
    maxHeight = maxH;
    XPLMSetWindowResizingLimits(mWindowID, minW, minH, maxW, maxH);
}

void
ImgWindow::RenderImGui(ImDrawData *draw_data)
{
    bp_panel_render(mWindowID, draw_data);
}

void
ImgWindow::translateToImguiSpace(int inX, int inY, float &outX, float &outY)
{
	outX = static_cast<float>(inX - mLeft);
	if (outX < 0.0f || outX > (float)(mRight - mLeft)) {
		outX = -FLT_MAX;
		outY = -FLT_MAX;
		return;
	}
	outY = static_cast<float>(mTop-inY);
	if (outY < 0.0f || outY > (float)(mTop - mBottom)) {
		outX = -FLT_MAX;
		outY = -FLT_MAX;
		return;
	}
}

void
ImgWindow::translateImguiToBoxel(float inX, float inY, int &outX, int &outY)
{
	outX = (int)(mLeft + inX);
	outY = (int)(mTop - inY);
}


void
ImgWindow::updateImgui()
{
	ImGui::SetCurrentContext(mImGuiContext);
	auto &io = ImGui::GetIO();
	int mouseX, mouseY;

	// transfer the window geometry to ImGui
	XPLMGetWindowGeometry(mWindowID, &mLeft, &mTop, &mRight, &mBottom);

	/*
	 * X-Plane stops sending cursor callbacks to a window as soon as the
	 * pointer leaves it.  Without an explicit refresh, ImGui keeps the last
	 * in-window MousePos and can leave a delayed tooltip open indefinitely.
	 * Poll the global pointer every frame so hover state is cleared even when
	 * the mouse is over the simulator or another window.
	 */
	XPLMGetMouseLocationGlobal(&mouseX, &mouseY);
	float px, py;
    translateToImguiSpace(mouseX, mouseY, px, py);
    io.AddMousePosEvent(px, py);

	float win_width = static_cast<float>(mRight - mLeft);
	float win_height = static_cast<float>(mTop - mBottom);

    // Needed to add this to prevent io.DeltaTime causing a CTD because when X-Plane starts FrameRatePeriod is equal to 0.0f
    float FrameRatePeriod = XPLMGetDataf(gFrameRatePeriodRef);
    if (FrameRatePeriod > 0.0f) {
        io.DeltaTime = XPLMGetDataf(gFrameRatePeriodRef);
    }
	io.DisplaySize = ImVec2(win_width, win_height);
	// in boxels, we're always scale 1, 1.
	io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
	bp_panel_new_frame();

	ImGui::SetNextWindowPos(ImVec2((float) 0.0, (float) 0.0), ImGuiCond_Always);
	ImGui::SetNextWindowSize(ImVec2(win_width, win_height), ImGuiCond_Always);

	// and construct the window
	ImGui::Begin(mWindowTitle.c_str(), nullptr, beforeBegin() | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
	buildInterface();
	ImGui::End();

	// finally, handle window focus.
	int hasKeyboardFocus = XPLMHasKeyboardFocus(mWindowID);
	if (io.WantTextInput && !hasKeyboardFocus) {
		XPLMTakeKeyboardFocus(mWindowID);
	}
	else if (!io.WantTextInput && hasKeyboardFocus) {
		XPLMTakeKeyboardFocus(nullptr);
		// reset keysdown otherwise we'll think any keys used to defocus the keyboard are still down!
        io.ClearInputKeys();
	}
	mFirstRender = false;
}

void
ImgWindow::DrawWindowCB(XPLMWindowID /* inWindowID */, void *inRefcon)
{
	
	auto *thisWindow = reinterpret_cast<ImgWindow *>(inRefcon);
	//printf("DrawWindowCB %d\n",thisWindow->GetVisible());
	thisWindow->updateImgui();

	ImGui::SetCurrentContext(thisWindow->mImGuiContext);
	ImGui::Render();

	thisWindow->RenderImGui(ImGui::GetDrawData());
    
    // Give subclasses a chance to do something after all rendering
    thisWindow->afterRendering();
    
    // Hack: Reset the Backspace key if in VR (see HandleKeyFuncCB for details)
    if (thisWindow->bResetBackspace) {
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiKey_Backspace, false);
        thisWindow->bResetBackspace = false;
    }
}

int
ImgWindow::HandleMouseClickCB(XPLMWindowID /* inWindowID */, int x, int y, XPLMMouseStatus inMouse, void *inRefcon)
{
	auto *thisWindow = reinterpret_cast<ImgWindow *>(inRefcon);
	return thisWindow->HandleMouseClickGeneric(x, y, inMouse, 0);
}

int
ImgWindow::HandleMouseClickGeneric(int x, int y, XPLMMouseStatus inMouse, int button)
{
	ImGui::SetCurrentContext(mImGuiContext);
	ImGuiIO& io = ImGui::GetIO();

    // Tell ImGui the mous position relative to the window
    float px, py;
    translateToImguiSpace(x, y, px, py);
    io.AddMousePosEvent(px, py);
    const int loc_x = px == -FLT_MAX ? -1 : int(px);       // local x, relative to top/left corner
    const int loc_y = py == -FLT_MAX ? -1 : int(py);
    const int dx = x - lastMouseDragX;          // dragged how far since last down/drag event?
    const int dy = y - lastMouseDragY;

    switch (inMouse) {
            
        case xplm_MouseDrag:
            io.AddMouseButtonEvent(button, true);
            if (button == 0) {
                pointerTravel = std::max(pointerTravel,
                    std::max(std::abs(x - pointerDownX), std::abs(y - pointerDownY)));
            }

            // Any kind of self-dragging/resizing only happens with a floating window in the sim
            if (button == 0 &&              // left button
                IsInsideSim() &&            // floating window in sim
                dragWhat &&                 // and if there actually _is_ dragging
                (dx != 0 || dy != 0))
            {
                // shall we drag the entire window?
                if (dragWhat.wnd)
                {
                    mLeft   += dx;                      // move the wdinow
                    mRight  += dx;
                    mTop    += dy;
                    mBottom += dy;
                } else {
                    // do we need to handle window resize?
                    if (dragWhat.left)   mLeft   += dx;
                    if (dragWhat.top)    mTop    += dy;
                    if (dragWhat.right)  mRight  += dx;
                    if (dragWhat.bottom) mBottom += dy;
                    
                    // Make sure resizing limits are honored
                    if (mRight-mLeft < minWidth)
                    {
                        if (dragWhat.left) mLeft = mRight - minWidth;
                        else mRight = mLeft + minWidth;
                    }
                    if (mRight-mLeft > maxWidth)
                    {
                        if (dragWhat.left) mLeft = mRight - maxWidth;
                        else mRight = mLeft + maxWidth;
                    }
                    if (mTop-mBottom < minHeight) {
                        if (dragWhat.top) mTop = mBottom + minHeight;
                        else mBottom = mTop - minHeight;
                    }
                    if (mTop-mBottom > maxHeight) {
                        if (dragWhat.top) mTop = mBottom + maxHeight;
                        else mBottom = mTop - maxHeight;
                    }
                    // FIXME: If we had to apply resizing restricitons, then mouse and window frame will now be out of synch
                }

                // Change window geometry
                constrainWindowDrag(x, y, mLeft, mTop, mRight, mBottom);
                SetWindowGeometry(mLeft, mTop, mRight, mBottom);
                // now that the window has moved under the mouse we need to update relative mouse pos
                translateToImguiSpace(x, y, px, py);
                io.AddMousePosEvent(px, py);
                // Update the last handled position
                lastMouseDragX = x;
                lastMouseDragY = y;
            }
            break;

        case xplm_MouseDown:
            io.AddMouseButtonEvent(button, true);
            if (button == 0) {
                pointerDownX = x;
                pointerDownY = y;
                pointerTravel = 0;
            }
            
            // Which part of the window would we drag, if any?
            dragWhat.clear();
            if (button == 0 &&              // left button
                IsInsideSim() &&            // floating window in simulator
                loc_x >= 0 && loc_y >= 0)   // valid local position
            {
                // shall we drag the entire window?
                if (IsInsideWindowDragArea(loc_x, loc_y))
                {
                    dragWhat.wnd = true;
                }
                // do we need to handle window resize?
                else if (bHandleWndResize)
                {
                    dragWhat.left   = loc_x <= WND_RESIZE_LEFT_WIDTH;
                    dragWhat.top    = loc_y <= WND_RESIZE_TOP_WIDTH;
                    dragWhat.right  = loc_x >= (mRight - mLeft) - WND_RESIZE_RIGHT_WIDTH;
                    dragWhat.bottom = loc_y >= (mTop - mBottom) - WND_RESIZE_BOTTOM_WIDTH;
                }
                // Anything to drag?
                if (dragWhat) {
                    // Remember pos in case of dragging
                    lastMouseDragX = x;
                    lastMouseDragY = y;
                }
            }
            break;
            
        case xplm_MouseUp:
            io.AddMouseButtonEvent(button, false);
            lastMouseDragX = lastMouseDragY = -1;
            dragWhat.clear();
            break;
        default:
            // dunno!
            break;
    }

    return 1;
}


static ImGuiKey
map_key(unsigned char key)
{
    if (key >= XPLM_VK_A && key <= XPLM_VK_Z)
        return ImGuiKey(ImGuiKey_A + key - XPLM_VK_A);
    switch (key) {
    case XPLM_VK_TAB: return ImGuiKey_Tab;
    case XPLM_VK_LEFT: return ImGuiKey_LeftArrow;
    case XPLM_VK_RIGHT: return ImGuiKey_RightArrow;
    case XPLM_VK_UP: return ImGuiKey_UpArrow;
    case XPLM_VK_DOWN: return ImGuiKey_DownArrow;
    case XPLM_VK_PRIOR: return ImGuiKey_PageUp;
    case XPLM_VK_NEXT: return ImGuiKey_PageDown;
    case XPLM_VK_HOME: return ImGuiKey_Home;
    case XPLM_VK_END: return ImGuiKey_End;
    case XPLM_VK_INSERT: return ImGuiKey_Insert;
    case XPLM_VK_DELETE: return ImGuiKey_Delete;
    case XPLM_VK_BACK: return ImGuiKey_Backspace;
    case XPLM_VK_SPACE: return ImGuiKey_Space;
    case XPLM_VK_RETURN: return ImGuiKey_Enter;
    case XPLM_VK_ESCAPE: return ImGuiKey_Escape;
    case XPLM_VK_ENTER: return ImGuiKey_KeypadEnter;
    default: return ImGuiKey_None;
    }
}

void
ImgWindow::HandleKeyFuncCB(XPLMWindowID, char inKey, XPLMKeyFlags flags,
    char virtualKey, void *refcon, int losingFocus)
{
    auto *window = static_cast<ImgWindow *>(refcon);
    ImGui::SetCurrentContext(window->mImGuiContext);
    auto &io = ImGui::GetIO();
    if (losingFocus) {
        io.AddFocusEvent(false);
        window->bResetBackspace = false;
        return;
    }
    const bool down = (flags & xplm_DownFlag) != 0;
    io.AddKeyEvent(ImGuiMod_Shift, (flags & xplm_ShiftFlag) != 0);
    io.AddKeyEvent(ImGuiMod_Alt, (flags & xplm_OptionAltFlag) != 0);
    io.AddKeyEvent(ImGuiMod_Ctrl, (flags & xplm_ControlFlag) != 0);
    const auto key = map_key(static_cast<unsigned char>(virtualKey));
    if (key == ImGuiKey_Backspace && !down)
        window->bResetBackspace = true;
    else if (key != ImGuiKey_None)
        io.AddKeyEvent(key, down);
    if (down && static_cast<unsigned char>(inKey) >= 32)
        io.AddInputCharacter(static_cast<unsigned char>(inKey));
}

XPLMCursorStatus
ImgWindow::HandleCursorFuncCB(
	XPLMWindowID         /*inWindowID*/,
	int                  x,
	int                  y,
	void *               inRefcon)
{
	auto *thisWindow = reinterpret_cast<ImgWindow *>(inRefcon);
	ImGui::SetCurrentContext(thisWindow->mImGuiContext);
	ImGuiIO& io = ImGui::GetIO();
	float outX, outY;
	thisWindow->translateToImguiSpace(x, y, outX, outY);
	io.AddMousePosEvent(outX, outY);
	//FIXME: Maybe we can support imgui's cursors a bit better?
	return xplm_CursorDefault;
	// Exclude resize regions handled by XPLM for self-styled windows:
	/*
	if (thisWindow->IsInsideSim() && thisWindow->bHandleWndResize &&
		(x < (thisWindow->mLeft + WND_RESIZE_LEFT_WIDTH) ||
		 x > (thisWindow->mRight - WND_RESIZE_RIGHT_WIDTH) ||
		 y > (thisWindow->mTop - WND_RESIZE_TOP_WIDTH) ||
		 y < (thisWindow->mBottom + WND_RESIZE_BOTTOM_WIDTH)))
	{
		// Defer to XPLM's hand cursor for managed resize grab regions:
		io.MouseDrawCursor = false;
		return xplm_CursorDefault;
	}

	// Have ImGui take over the mouse cursor for the rest:
	io.MouseDrawCursor = true;
	return xplm_CursorHidden;
	*/
}

int
ImgWindow::HandleMouseWheelFuncCB(
	XPLMWindowID         /*inWindowID*/,
	int                  x,
	int                  y,
	int                  wheel,
	int                  clicks,
	void *               inRefcon)
{
	auto *thisWindow = reinterpret_cast<ImgWindow *>(inRefcon);
	ImGui::SetCurrentContext(thisWindow->mImGuiContext);
	ImGuiIO& io = ImGui::GetIO();

	float outX, outY;
	thisWindow->translateToImguiSpace(x, y, outX, outY);
	io.AddMousePosEvent(outX, outY);
	switch (wheel) {
	case 0:
		io.AddMouseWheelEvent(0, float(clicks));
		break;
	case 1:
		io.AddMouseWheelEvent(float(clicks), 0);
		break;
	default:
		// unknown wheel
		break;
	}
	return 1;
}

int
ImgWindow::HandleRightClickFuncCB(XPLMWindowID /* inWindowID */, int x, int y, XPLMMouseStatus inMouse, void *inRefcon)
{
	auto *thisWindow = reinterpret_cast<ImgWindow *>(inRefcon);
	return thisWindow->HandleMouseClickGeneric(x, y, inMouse, 1);
}


void
ImgWindow::SetWindowTitle(const std::string &title)
{
	mWindowTitle = title;
	XPLMSetWindowTitle(mWindowID, mWindowTitle.c_str());
}

void
ImgWindow::SetVisible(bool inIsVisible)
{
	if (inIsVisible)
		moveForVR();
	if (GetVisible() == inIsVisible) {
		// if the state is already correct, no-op.
		return;
	}
	if (inIsVisible) {
		if (!onShow()) {
			// chance to early abort.
			return;
		}
	}
	XPLMSetWindowIsVisible(mWindowID, inIsVisible);
}

void
ImgWindow::moveForVR()
{
	// if we're trying to display the window, check the state of the VR flag
	// - if we're VR enabled, explicitly move the window to the VR world.
	if (XPLMGetDatai(gVrEnabledRef)) {
			XPLMSetWindowPositioningMode(mWindowID, xplm_WindowVR, 0);
		} else {
			if (IsInVR()) {
				XPLMSetWindowPositioningMode(mWindowID, mPreferredLayer, -1);
			}
		}
}

bool
ImgWindow::GetVisible() const
{
	return XPLMGetWindowIsVisible(mWindowID) != 0;
}


bool
ImgWindow::onShow()
{
	return true;
}

void
ImgWindow::SetWindowDragArea (int left, int top, int right, int bottom)
{
    dragLeft    = left;
    dragTop     = top;
    dragRight   = right;
    dragBottom  = bottom;
}

void
ImgWindow::ClearWindowDragArea ()
{
    dragLeft = dragTop = dragRight = dragBottom = -1;
}

bool
ImgWindow::HasWindowDragArea (int* pL, int* pT,
                              int* pR, int* pB) const
{
    // return definition if requested
    if (pL) *pL = dragLeft;
    if (pT) *pT = dragTop;
    if (pR) *pR = dragRight;
    if (pB) *pB = dragBottom;
    
    // is a valid drag area defined?
    return
    dragLeft  >= 0          && dragTop    >= 0 &&
    dragRight >  dragLeft   && dragBottom >= dragTop;
}

bool
ImgWindow::IsInsideWindowDragArea (int x, int y) const
{
    // values outside the window aren't valid
    if (x == -FLT_MAX || y == -FLT_MAX)
        return false;
    
    // is a drag area defined in the first place?
    if (!HasWindowDragArea())
        return false;
    
    // inside the defined drag area?
    return
    dragLeft <= x && x <= dragRight &&
    dragTop  <= y && y <= dragBottom;
}

void
ImgWindow::SafeDelete()
{
	sPendingDestruction.push(this);
	if (sSelfDestructHandler == nullptr) {
        XPLMCreateFlightLoop_t flParams{
            sizeof(flParams),
            xplm_FlightLoop_Phase_BeforeFlightModel,
            &ImgWindow::SelfDestructCallback,
            nullptr,
        };
        sSelfDestructHandler = XPLMCreateFlightLoop(&flParams);
	}
	XPLMScheduleFlightLoop(sSelfDestructHandler, -1, 1);
}

std::queue<ImgWindow *>  ImgWindow::sPendingDestruction;
XPLMFlightLoopID         ImgWindow::sSelfDestructHandler = nullptr;

float
ImgWindow::SelfDestructCallback(float /*inElapsedSinceLastCall*/,
                                float /*inElapsedTimeSinceLastFlightLoop*/,
                                int   /*inCounter*/,
                                void* /*inRefcon*/)
{
    while (!sPendingDestruction.empty()) {
        auto *thisObj = sPendingDestruction.front();
        sPendingDestruction.pop();
        delete thisObj;
    }
    return 0;
}

