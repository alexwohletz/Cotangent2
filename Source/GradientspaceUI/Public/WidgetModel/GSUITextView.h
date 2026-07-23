// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIStringSource.h"
#include "WidgetModel/GSUIText.h"
#include "Core/gs_debug.h"


namespace GS
{

class GRADIENTSPACEUI_API TextView : public ValueWidget
{
public:
	TextView(const std::string& label);
	TextView(const std::string& label, StringSourcePtr ValueSource);
	TextView(TextPtr LabelSource, StringSourcePtr ValueSource);

	virtual std::string GetValue() const {
		return Value->GetValue();
	}

	virtual void SetValue(std::string newValue) {
		Value->SetValue(newValue);
		ValueWidget::NotifyValueModified();
	}

	virtual bool GetIsEnabled() const override {
		return Widget::GetIsEnabled() && Value->IsEditable();
	}

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

	void SetEnableMultiLine(bool bEnable) {
		bMultiLine = bEnable;
	}

	bool GetIsMultiLine() const {
		return bMultiLine;
	}

protected:
	StringSourcePtr Value;
	TextPtr Label;
	bool bMultiLine = false;
	bool bShowLabel = true;
};
typedef std::shared_ptr<TextView> TextViewPtr;

}