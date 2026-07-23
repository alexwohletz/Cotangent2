// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "GradientspaceUIPlatform.h"
#include "Math/GSIntVector2.h"
#include "Math/GSVector2.h"

namespace GS 
{

enum class EWidgetType
{
	Unknown = 0,
	Checkbox = 1,
	RealSlider = 2,
	IntSlider = 3,

	EnumComboSelector = 20,
	EnumButtonSet = 21,

	TextEntry = 30,
	RealTextEntry = 31,
	IntTextEntry = 32,
	PromptEntry = 33,

	TextView = 40,

	ColorPicker = 50,

	ActionButton = 100,
	ToggleButton = 101,
	ToggleButtonSet = 102,

	Spacer = 110,
	Separator = 111,

	ControlPanel = 1000,
	Toolbar = 1001,
	HotkeyReference = 1002,

	CustomWidget = 65536
};


struct GRADIENTSPACEUI_API WidgetTypeInfo
{
	EWidgetType		WidgetType;
	int32_t			ExtendedType = 0;

	WidgetTypeInfo(EWidgetType widgetType) { 
		WidgetType = widgetType; 
	}
	WidgetTypeInfo(EWidgetType widgetType, int32_t extendedType) {
		WidgetType = widgetType;
		ExtendedType = extendedType;
	}
};


struct GRADIENTSPACEUI_API WidgetStateFlags
{
	bool bIsEnabled = true;
	bool bIsVisible = true;
};


struct GRADIENTSPACEUI_API ViewportPlacementFlags
{
	//! if true, widget position should be determined programatically, and window is not repositionable
	bool bFixedPosition = false;
	//! relative position of anchor point on widget box - (0,0) is top left, (1,1) is bottom-right
	Vector2f AnchorPosT = Vector2f::Zero();
	//! relative position of anchor-target-point in viewport - (0,0) is top left, (1,1) is bottom-right
	Vector2f ViewportPosT = Vector2f::Zero();
	//! offset/translation of window in viewport coordinates (ie absolute pixel-ish units...should make this a relative value somehow?)
	Vector2i FixedOffset = Vector2i::Zero();

	// these are measured in units of "text height", ie standard text height
	Vector2i SizeRangeX = Vector2i(0, 99999);
	Vector2i SizeRangeY = Vector2i(0, 99999);

	// Auto-fit widget to contents along X/Y axes.
	// size range *should* still be respected....
	bool bAutoFitX = false;
	bool bAutoFitY = false;

	void SetFixedSize(int FixedX = -1, int FixedY = -1) {
		if (FixedX != -1) SizeRangeX = Vector2i(FixedX, FixedX);
		if (FixedY != -1) SizeRangeY = Vector2i(FixedY, FixedY);
	}
	bool IsFixedWidth() const { return SizeRangeX.X != 0 && SizeRangeX.X == SizeRangeX.Y; }
	bool IsFixedHeight() const { return SizeRangeY.X != 0 && SizeRangeY.X == SizeRangeY.Y; }
};



struct GRADIENTSPACEUI_API TopLevelWidgetConfig
{
	ViewportPlacementFlags ViewportPlacement = ViewportPlacementFlags();
};


enum class EWidgetBackend
{
	ImGui = 0
};


enum class EWidgetBehaviorFlags
{
	HideIfDisabled = 0,
	AllowCollapse = 1,
	HideLabel = 2
};


struct GRADIENTSPACEUI_API WidgetBehaviorInfo
{
	uint8_t HideIfDisabled : 1;
	uint8_t AllowCollapse : 1;
	uint8_t HideLabel : 1;

	WidgetBehaviorInfo() {
		Reset();
	}

	WidgetBehaviorInfo(EWidgetBehaviorFlags Flag) {
		Reset();
		SetFlag(Flag);
	}

	WidgetBehaviorInfo(EWidgetBehaviorFlags Flag1, EWidgetBehaviorFlags Flag2) {
		Reset();
		SetFlag(Flag1);
		SetFlag(Flag2);
	}

	inline static WidgetBehaviorInfo Defaults() {
		WidgetBehaviorInfo f;
		f.Reset();
		return f;
	}

	void Reset() {
		HideIfDisabled = 0;
		AllowCollapse = 0;
		HideLabel = 0;
	}

	void SetFlag(EWidgetBehaviorFlags flag) {
		switch (flag) {
			case EWidgetBehaviorFlags::HideIfDisabled: HideIfDisabled = 1; break;
			case EWidgetBehaviorFlags::AllowCollapse: AllowCollapse = 1; break;
			case EWidgetBehaviorFlags::HideLabel: HideLabel = 1; break;
		}
	}
};




}