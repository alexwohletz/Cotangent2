// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUITextView.h"
#include "Core/gs_debug.h"

using namespace GS;

GS::TextView::TextView(const std::string& label)
	: ValueWidget(EWidgetType::TextView)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	Value = std::make_shared<StringSource>();
	Value->InitializeLocal("");
}

GS::TextView::TextView(const std::string& label, StringSourcePtr ValueSource)
	: ValueWidget(EWidgetType::TextView)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}

GS::TextView::TextView(TextPtr LabelSource, StringSourcePtr ValueSource)
	: ValueWidget(EWidgetType::TextView)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}
