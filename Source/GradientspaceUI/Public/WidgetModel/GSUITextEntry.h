// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIStringSource.h"
#include "WidgetModel/GSUIText.h"
#include "Core/gs_debug.h"


namespace GS
{

class GRADIENTSPACEUI_API TextEntry : public ValueWidget
{
public:
	TextEntry(const std::string& label);
	TextEntry(const std::string& label, StringSourcePtr ValueSource);
	TextEntry(TextPtr LabelSource, StringSourcePtr ValueSource);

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
};
typedef std::shared_ptr<TextEntry> TextEntryPtr;

}