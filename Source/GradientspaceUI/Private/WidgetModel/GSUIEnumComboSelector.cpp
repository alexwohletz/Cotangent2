// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "Core/gs_debug.h"

using namespace GS;


GS::EnumComboSelector::EnumComboSelector(const std::string& label, EnumSourcePtr ValueSource)
	: ValueWidget(EWidgetType::EnumComboSelector)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ValueSource);
	EnumValue = ValueSource;
}

GS::EnumComboSelector::EnumComboSelector(TextPtr LabelSource, EnumSourcePtr ValueSource)
	: ValueWidget(EWidgetType::EnumComboSelector)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ValueSource);
	EnumValue = ValueSource;
}
