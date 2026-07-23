// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIToggleButton.h"

using namespace GS;



GS::ToggleButton::ToggleButton(const std::string& label, BoolSourcePtr ToggleSource)
	: Widget(EWidgetType::ToggleButton)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ToggleSource);
	Toggle = ToggleSource;
}

GS::ToggleButton::ToggleButton(TextPtr LabelSource, BoolSourcePtr ToggleSource)
	: Widget(EWidgetType::ToggleButton)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ToggleSource);
	Toggle = ToggleSource;
}