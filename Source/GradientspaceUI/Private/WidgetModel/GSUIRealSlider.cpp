// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIRealSlider.h"
#include "Core/gs_debug.h"

using namespace GS;

GS::RealSlider::RealSlider(const std::string& label)
	: ValueWidget(EWidgetType::RealSlider)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	Value = std::make_shared<DoubleSource>();
	Value->InitializeLocal(true);
}

GS::RealSlider::RealSlider(const std::string& label, DoubleSourcePtr ValueSource)
	: ValueWidget(EWidgetType::RealSlider)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}

GS::RealSlider::RealSlider(TextPtr LabelSource, DoubleSourcePtr ValueSource)
	: ValueWidget(EWidgetType::RealSlider)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}
