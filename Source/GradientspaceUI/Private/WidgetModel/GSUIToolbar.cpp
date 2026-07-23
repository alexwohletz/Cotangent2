// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIToolbar.h"
#include "Core/gs_debug.h"

using namespace GS;


GS::Toolbar::Toolbar(const std::string& label)
	: Widget(EWidgetType::Toolbar)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);
}

GS::Toolbar::Toolbar(TextPtr LabelSource)
	: Widget(EWidgetType::Toolbar)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
}


void GS::Toolbar::ClearAll()
{
	Items.clear();
}

int GS::Toolbar::AddWidget(WidgetPtr Widget)
{
	int N = (int)Items.size();
	for (int i = 0; i < N; ++i) {
		if (Items[i].Widget == Widget)
			return i;
	}
	int NewIndex = (int)Items.size();
	ToolbarItem NewItem;
	NewItem.Widget = Widget;
	Items.push_back(NewItem);
	return NewIndex;
}
