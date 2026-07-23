// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include <string>
#include <functional>


namespace GS
{

struct GRADIENTSPACEUI_API SimpleMenuItem
{
	std::string Label;
	std::string Tooltip;

	std::function<bool()> IsEnabled;
	std::function<void()> Action;
};



class GRADIENTSPACEUI_API SimpleMenuSource
{
public:

	inline void AddItem(SimpleMenuItem&& item) {
		Items.push_back(std::move(item));
	}

	inline int NumItems() const { return (int)Items.size(); }

	inline const std::vector<SimpleMenuItem>& GetItems() const { return Items; }

protected:
	std::vector<SimpleMenuItem> Items;
};



}