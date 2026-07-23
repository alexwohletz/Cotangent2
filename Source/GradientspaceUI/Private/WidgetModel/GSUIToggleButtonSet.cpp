// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIToggleButtonSet.h"

using namespace GS;


GS::ToggleButtonSet::ToggleButtonSet(const std::string& label)
	: Widget(EWidgetType::ToggleButtonSet)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);
}

GS::ToggleButtonSet::ToggleButtonSet(TextPtr LabelSource)
	: Widget(EWidgetType::ToggleButtonSet)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
}

void GS::ToggleButtonSet::AddToggle(
	const std::string& ItemLabel,
	BoolSourcePtr ItemSource,
	const std::string& ItemTooltip)
{
	gs_debug_assert(!!ItemSource);
	Toggles.push_back(ToggleItem{ ItemLabel, ItemTooltip, ItemSource });
}
