// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"


namespace GS
{


template<typename WidgetType>
class WidgetBuilder
{
public:
	std::shared_ptr<WidgetType> widget;

	WidgetBuilder(std::shared_ptr<WidgetType> widgetIn)
		: widget(widgetIn)
	{ }

	WidgetBuilder& SetHideIfDisabled(bool bSet = true) {
		widget->SetHideIfDisabled(bSet);
		return *this;
	}

	WidgetBuilder& SetTooltip(const std::string& TooltipText) {
		widget->SetTooltip(TooltipText);
		return *this;
	}

	WidgetBuilder& SetHideLabel(bool bSet = true) {
		widget->SetHideLabel(bSet);
		return *this;
	}

	WidgetBuilder& SetIsVisibleAccessor(std::function<bool()> func) {
		widget->SetIsVisibleAccessor(std::move(func));
		return *this;
	}

	operator std::shared_ptr<WidgetType>() const {
		return widget;
	}

	operator GS::WidgetPtr() const {
		return widget;
	}
};



template<typename ValueWidgetType>
class ValueWidgetBuilder : public WidgetBuilder<ValueWidgetType>
{
public:
	ValueWidgetBuilder(std::shared_ptr<ValueWidgetType> widgetIn) : WidgetBuilder<ValueWidgetType>(widgetIn)
	{ }

	ValueWidgetBuilder& SetOnModifiedCallback(std::function<void()> callback)
	{
		this->widget->SetValueModifiedCallback(callback);
		return *this;
	}

};





}