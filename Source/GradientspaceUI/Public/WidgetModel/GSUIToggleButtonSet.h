// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIBoolSource.h"
#include "WidgetModel/GSUIText.h"
#include "Core/gs_debug.h"

#include <functional>
#include <string>
#include <vector>


namespace GS
{


// Lightweight description of a single toggle in a ToggleButtonSet, used by
// WidgetFactory to construct the BoolSource for each entry.
struct GRADIENTSPACEUI_API ToggleButtonSetItem
{
	std::string Label;
	std::string Tooltip;
	bool* BoolPointer = nullptr;
	std::function<bool()> IsEditableFunc;
};


class GRADIENTSPACEUI_API ToggleButtonSet : public Widget
{
public:
	ToggleButtonSet(const std::string& label);
	ToggleButtonSet(TextPtr LabelSource);

	struct ToggleItem
	{
		std::string Label;
		std::string Tooltip;
		BoolSourcePtr Source;
	};

	virtual void AddToggle(
		const std::string& ItemLabel,
		BoolSourcePtr ItemSource,
		const std::string& ItemTooltip = std::string());

	virtual int GetNumToggles() const {
		return (int)Toggles.size();
	}

	virtual bool GetChecked(int Index) const {
		return Toggles[Index].Source->GetValue();
	}

	virtual void SetChecked(int Index, bool bNewValue) {
		Toggles[Index].Source->SetValue(bNewValue);
	}

	virtual const std::string& GetItemLabel(int Index) const {
		return Toggles[Index].Label;
	}

	virtual const std::string& GetItemTooltip(int Index) const {
		return Toggles[Index].Tooltip;
	}

	virtual bool GetItemEnabled(int Index) const {
		return Toggles[Index].Source->IsEditable();
	}

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

	//! When set, the entire ToggleButtonSet is treated as disabled while this returns false.
	//! Combine with SetHideIfDisabled() to hide the whole widget under a runtime condition.
	void SetIsEditableFunc(std::function<bool()> Func) {
		IsEditableFunc = std::move(Func);
	}

	virtual bool GetIsEnabled() const override {
		if (Widget::GetIsEnabled() == false)
			return false;
		return (IsEditableFunc) ? IsEditableFunc() : true;
	}

protected:
	TextPtr Label;
	std::vector<ToggleItem> Toggles;
	std::function<bool()> IsEditableFunc;
};
typedef std::shared_ptr<ToggleButtonSet> ToggleButtonSetPtr;


}
