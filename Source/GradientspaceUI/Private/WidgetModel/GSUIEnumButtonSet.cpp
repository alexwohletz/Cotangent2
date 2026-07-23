// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIEnumButtonSet.h"
#include "Core/gs_debug.h"

using namespace GS;


GS::EnumButtonSet::EnumButtonSet(const std::string& label, EnumSourcePtr ValueSource)
	: ValueWidget(EWidgetType::EnumButtonSet)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ValueSource);
	EnumValue = ValueSource;
}

GS::EnumButtonSet::EnumButtonSet(TextPtr LabelSource, EnumSourcePtr ValueSource)
	: ValueWidget(EWidgetType::EnumButtonSet)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ValueSource);
	EnumValue = ValueSource;
}
