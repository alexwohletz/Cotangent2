// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIRealTextEntry.h"
#include "Core/gs_debug.h"

using namespace GS;

GS::RealTextEntry::RealTextEntry(const std::string& label)
	: ValueWidget(EWidgetType::RealTextEntry)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	Value = std::make_shared<DoubleSource>();
	Value->InitializeLocal(true);
}

GS::RealTextEntry::RealTextEntry(const std::string& label, DoubleSourcePtr ValueSource)
	: ValueWidget(EWidgetType::RealTextEntry)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}

GS::RealTextEntry::RealTextEntry(TextPtr LabelSource, DoubleSourcePtr ValueSource)
	: ValueWidget(EWidgetType::RealTextEntry)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}
