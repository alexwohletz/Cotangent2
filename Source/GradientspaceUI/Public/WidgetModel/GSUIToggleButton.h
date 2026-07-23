// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIBoolSource.h"
#include "WidgetModel/GSUIText.h"
#include "Core/gs_debug.h"


namespace GS
{

class GRADIENTSPACEUI_API ToggleButton : public Widget
{
public:
	ToggleButton(const std::string& label, BoolSourcePtr ToggleSource);
	ToggleButton(TextPtr LabelSource, BoolSourcePtr ToggleSource);

	virtual bool GetChecked() const {
		return Toggle->GetValue();
	}

	virtual void SetChecked(bool bNewValue) {
		Toggle->SetValue(bNewValue);
	}

	virtual bool GetIsEnabled() const override {
		return Widget::GetIsEnabled() && Toggle->IsEditable();
	}

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

protected:
	BoolSourcePtr Toggle;
	TextPtr Label;
};

typedef std::shared_ptr<ToggleButton> ToggleButtonPtr;

}