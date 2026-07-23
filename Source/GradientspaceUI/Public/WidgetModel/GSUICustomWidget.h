// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"

namespace GS
{

class GRADIENTSPACEUI_API CustomWidget : public Widget
{
public:
	CustomWidget(int CustomType = 0);

	// override and do imgui-type stuff here
	virtual void DrawImmediate(EWidgetBackend backendType) {}

	//! Return true while this widget should absorb the Escape key (typically: while
	//! a modal-ish dialog is open and would dismiss / cancel on Escape). When true,
	//! the framework will (a) set ImGui::SetNextFrameWantCaptureKeyboard so the
	//! GS-side global hotkey subsystem also treats the keyboard as claimed, and
	//! (b) call HandleEscape() on the first Escape key-down that frame.
	//! Defaults to false so existing CustomWidget subclasses are unaffected.
	virtual bool WantsHandleEscape() const { return false; }

	//! Called by the framework on Escape key-down when WantsHandleEscape() returned
	//! true. Typical implementation: hide the widget and cancel any in-flight work.
	virtual void HandleEscape() {}
};

typedef std::shared_ptr<CustomWidget> CustomWidgetPtr;

}