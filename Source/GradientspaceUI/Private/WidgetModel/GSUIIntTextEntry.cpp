// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIIntTextEntry.h"
#include "Core/gs_debug.h"

using namespace GS;

GS::IntTextEntry::IntTextEntry(const std::string& label)
	: ValueWidget(EWidgetType::IntTextEntry)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	Value = std::make_shared<Int32Source>();
	Value->InitializeLocal(true);
}

GS::IntTextEntry::IntTextEntry(const std::string& label, Int32SourcePtr ValueSource)
	: ValueWidget(EWidgetType::IntTextEntry)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}

GS::IntTextEntry::IntTextEntry(TextPtr LabelSource, Int32SourcePtr ValueSource)
	: ValueWidget(EWidgetType::IntTextEntry)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}
