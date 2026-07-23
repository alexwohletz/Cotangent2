// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIBoolSource.h"
#include "WidgetModel/GSUIText.h"
#include "Core/gs_debug.h"


namespace GS
{

class GRADIENTSPACEUI_API Checkbox : public ValueWidget
{
public:
	Checkbox(const std::string& label);
	Checkbox(const std::string& label, BoolSourcePtr ValueSource);
	Checkbox(TextPtr LabelSource, BoolSourcePtr ValueSource);

	virtual bool GetChecked() const {
		return Value->GetValue();
	}

	virtual void SetChecked(bool bNewValue) {
		Value->SetValue(bNewValue);
		ValueWidget::NotifyValueModified();
	}

	virtual bool GetIsEnabled() const override {
		return Widget::GetIsEnabled() && Value->IsEditable();
	}

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

protected:
	BoolSourcePtr Value;
	TextPtr Label;
};
typedef std::shared_ptr<Checkbox> CheckboxPtr;

}