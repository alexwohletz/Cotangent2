// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIActionButton.h"

using namespace GS;



GS::ActionButton::ActionButton(const std::string& label, ActionSourcePtr ActionSource)
	: Widget(EWidgetType::ActionButton)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ActionSource);
	Action = ActionSource;
}

GS::ActionButton::ActionButton(TextPtr LabelSource, ActionSourcePtr ActionSource)
	: Widget(EWidgetType::ActionButton)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ActionSource);
	Action = ActionSource;

}