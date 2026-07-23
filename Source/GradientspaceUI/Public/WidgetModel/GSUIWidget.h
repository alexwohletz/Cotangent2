// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUITypes.h"

#include <memory>
#include <functional>

namespace GS
{

class GRADIENTSPACEUI_API Widget
{
public:
	virtual ~Widget() {}

	const WidgetTypeInfo& GetWidgetTypeInfo() const { return TypeInfo; }

	virtual bool GetIsVisible() const {
		if (is_visible_func) return is_visible_func();
		return StateFlags.bIsVisible;
	}
	virtual void SetIsVisible(bool bSetVisible) {
		StateFlags.bIsVisible = bSetVisible;
	}

	//! Install a per-frame visibility predicate. When set, GetIsVisible() defers to
	//! the lambda instead of reading the StateFlags.bIsVisible flag — useful for
	//! widgets that need to appear/disappear based on dynamic tool state without
	//! callers having to plumb SetIsVisible(...) calls through every mutation site.
	Widget& SetIsVisibleAccessor(std::function<bool()> func) {
		is_visible_func = std::move(func);
		return *this;
	}

	virtual bool GetIsEnabled() const {
		return StateFlags.bIsEnabled;
	}
	virtual void SetIsEnabled(bool bSetEnabled) {
		StateFlags.bIsEnabled = bSetEnabled;
	}
	

	virtual WidgetBehaviorInfo GetBehaviorInfo() const { return BehaviorInfo; }
	virtual void SetBehaviorInfo(WidgetBehaviorInfo newInfo) { BehaviorInfo = newInfo; }

	Widget& SetHideIfDisabled(bool bSet = true) {
		BehaviorInfo.HideIfDisabled = (bSet) ? 1 : 0;
		return *this;
	}
	Widget& SetAllowCollapse(bool bSet = true) {
		BehaviorInfo.AllowCollapse = (bSet) ? 1 : 0;
		return *this;
	}
	Widget& SetHideLabel(bool bSet = true) {
		BehaviorInfo.HideLabel = (bSet) ? 1 : 0;
		return *this;
	}

	/**
	 * Check the various conditions under which a Widget might be hidden.
	 * Note that we must call virtual functions here as they may be overridden in Widget implementations
	 */
	virtual bool DetermineIsVisible() const {
		if (GetIsVisible() == false)
			return false;
		if (GetBehaviorInfo().HideIfDisabled == 1 && GetIsEnabled() == false)
			return false;
		return true;
	}


	/*
	 * Tooltip support
	 */
	inline void SetTooltip(const std::string& TooltipText) { Tooltip = TooltipText; }
	inline bool HasTooltip() const { return !Tooltip.empty(); }
	inline const std::string& GetTooltip() const { return Tooltip; }

protected:
	Widget(WidgetTypeInfo typeInfo)
		: TypeInfo(typeInfo),
		BehaviorInfo(WidgetBehaviorInfo::Defaults())
	{
	}

	WidgetTypeInfo TypeInfo;
	WidgetStateFlags StateFlags;
	WidgetBehaviorInfo BehaviorInfo;

	std::string Tooltip;
	std::function<bool()> is_visible_func;
};
typedef std::shared_ptr<Widget> WidgetPtr;



/**
 * ValueWidget is a Widget that represents some user-exposed Value, eg like
 * a checkbox, slider, text-entry, etc
 */
class GRADIENTSPACEUI_API ValueWidget : public Widget
{
public:


	Widget& SetValueModifiedCallback(
		std::function<void()> valueModifiedCallback)
	{
		on_value_modified_callback = std::move(valueModifiedCallback);
		return *this;
	}

	virtual void NotifyValueModified()
	{
		if (on_value_modified_callback)
			on_value_modified_callback();
	}

protected:
	ValueWidget(WidgetTypeInfo typeInfo) : Widget(typeInfo)
	{
	}

	std::function<void()> on_value_modified_callback;
};


}