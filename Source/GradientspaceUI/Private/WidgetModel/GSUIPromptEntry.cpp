// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIPromptEntry.h"

using namespace GS;

GS::PromptEntry::PromptEntry(const std::string& label)
	: TextEntry(label)
{
	TypeInfo = WidgetTypeInfo(EWidgetType::PromptEntry);
}

GS::PromptEntry::PromptEntry(const std::string& label, StringSourcePtr ValueSource)
	: TextEntry(label, ValueSource)
{
	TypeInfo = WidgetTypeInfo(EWidgetType::PromptEntry);
}

GS::PromptEntry::PromptEntry(TextPtr LabelSource, StringSourcePtr ValueSource)
	: TextEntry(LabelSource, ValueSource)
{
	TypeInfo = WidgetTypeInfo(EWidgetType::PromptEntry);
}
