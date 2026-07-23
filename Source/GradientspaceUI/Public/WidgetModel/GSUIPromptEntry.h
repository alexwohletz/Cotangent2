// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUITextEntry.h"


namespace GS
{

// Multi-line text entry that always renders as a compact preview frame in-panel
// and pops up a roomy editor on click. Use this for prompts / large free-text
// fields that would otherwise balloon a side panel.
class GRADIENTSPACEUI_API PromptEntry : public TextEntry
{
public:
	PromptEntry(const std::string& label);
	PromptEntry(const std::string& label, StringSourcePtr ValueSource);
	PromptEntry(TextPtr LabelSource, StringSourcePtr ValueSource);
};
typedef std::shared_ptr<PromptEntry> PromptEntryPtr;

}
