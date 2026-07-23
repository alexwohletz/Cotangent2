// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUITextEntry.h"
#include "Core/gs_debug.h"

using namespace GS;

GS::TextEntry::TextEntry(const std::string& label)
	: ValueWidget(EWidgetType::TextEntry)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	Value = std::make_shared<StringSource>();
	Value->InitializeLocal("");
}

GS::TextEntry::TextEntry(const std::string& label, StringSourcePtr ValueSource)
	: ValueWidget(EWidgetType::TextEntry)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);

	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}

GS::TextEntry::TextEntry(TextPtr LabelSource, StringSourcePtr ValueSource)
	: ValueWidget(EWidgetType::TextEntry)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
	gs_debug_assert(!!ValueSource);
	Value = ValueSource;
}
