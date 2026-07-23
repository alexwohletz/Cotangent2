// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIIntSlider.h"
#include "Core/gs_debug.h"

using namespace GS;

GS::IntSlider::IntSlider(const std::string& label)
	: ValueWidget(EWidgetType::IntSlider)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	Value = std::make_shared<Int32Source>();
	Value->InitializeLocal(true);
}

GS::IntSlider::IntSlider(const std::string& label, Int32SourcePtr ValueSource)
	: ValueWidget(EWidgetType::IntSlider)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}

GS::IntSlider::IntSlider(TextPtr LabelSource, Int32SourcePtr ValueSource)
	: ValueWidget(EWidgetType::IntSlider)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}
