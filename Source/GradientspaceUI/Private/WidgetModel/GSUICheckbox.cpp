// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUICheckbox.h"
#include "Core/gs_debug.h"

using namespace GS;


GS::Checkbox::Checkbox(const std::string& label)
	: ValueWidget(EWidgetType::Checkbox)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	Value = std::make_shared<BoolSource>();
	Value->InitializeLocal(true);
}

GS::Checkbox::Checkbox(const std::string& label, BoolSourcePtr ValueSource)
	: ValueWidget(EWidgetType::Checkbox)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}

GS::Checkbox::Checkbox(TextPtr LabelSource, BoolSourcePtr ValueSource)
	: ValueWidget(EWidgetType::Checkbox)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}