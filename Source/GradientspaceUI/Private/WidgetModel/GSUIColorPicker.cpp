// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIColorPicker.h"
#include "Core/gs_debug.h"

using namespace GS;

GS::ColorPicker::ColorPicker(const std::string& label)
	: ValueWidget(EWidgetType::ColorPicker)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	Value = std::make_shared<Color3Source>();
	Value->InitializeLocal(Vector4f(1, 1, 1, 1));
}

GS::ColorPicker::ColorPicker(const std::string& label, Color3SourcePtr ValueSource)
	: ValueWidget(EWidgetType::ColorPicker)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}

GS::ColorPicker::ColorPicker(TextPtr LabelSource, Color3SourcePtr ValueSource)
	: ValueWidget(EWidgetType::ColorPicker)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}
