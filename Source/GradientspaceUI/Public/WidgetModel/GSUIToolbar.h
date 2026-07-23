// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIText.h"
#include "Math/GSIndex2.h"
#include "Core/FunctionRef.h"
#include <vector>


namespace GS
{

struct GRADIENTSPACEUI_API ToolbarStyle
{
	bool bVertical = false;
	bool bEqualItemWidth = true;
};


class GRADIENTSPACEUI_API Toolbar : public Widget
{
public:
	Toolbar(const std::string& label);
	Toolbar(TextPtr LabelSource);

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

	void ClearAll();

	int AddWidget(WidgetPtr Widget);

	const ToolbarStyle& GetToolbarStyle() const { return this->Style; }
	void SetToolbarStyle(const ToolbarStyle& NewStyle) { this->Style = NewStyle; }

protected:
	TextPtr Label;
	ToolbarStyle Style;

	struct ToolbarItem
	{
		WidgetPtr Widget;
	};
	std::vector<ToolbarItem> Items;

public:

	virtual void EnumerateWidgets(
		FunctionRef<void(int WidgetIndex, WidgetPtr Widget)> WidgetFunc,
		bool bOnlyVisible = true) const
	{
		int N = (int)Items.size();
		for (int i = 0; i < N; ++i) {
			if (bOnlyVisible && Items[i].Widget->DetermineIsVisible() == false)
				continue;
			WidgetFunc(i, Items[i].Widget);
		}
	}

};

}