// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIIntSource.h"
#include "WidgetModel/GSUIText.h"
#include "Core/gs_debug.h"


namespace GS
{

class GRADIENTSPACEUI_API IntTextEntry : public ValueWidget
{
public:
	IntTextEntry(const std::string& label);
	IntTextEntry(const std::string& label, Int32SourcePtr ValueSource);
	IntTextEntry(TextPtr LabelSource, Int32SourcePtr ValueSource);

	virtual int GetValue() const {
		return Value->GetValue();
	}

	virtual void SetValue(int newValue) {
		Value->SetValue(newValue);
		ValueWidget::NotifyValueModified();
	}

	virtual bool GetIsEnabled() const override {
		return Widget::GetIsEnabled() && Value->IsEditable();
	}

	virtual Vector2i GetClampRange() const {
		return Value->GetClampRange();
	}

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

protected:
	Int32SourcePtr Value;
	TextPtr Label;
};
typedef std::shared_ptr<IntTextEntry> IntTextEntryPtr;

}