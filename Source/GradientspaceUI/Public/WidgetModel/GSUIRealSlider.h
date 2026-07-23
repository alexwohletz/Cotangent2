// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIRealSource.h"
#include "WidgetModel/GSUIText.h"
#include "Core/gs_debug.h"


namespace GS
{

class GRADIENTSPACEUI_API RealSlider : public ValueWidget
{
public:
	RealSlider(const std::string& label);
	RealSlider(const std::string& label, DoubleSourcePtr ValueSource);
	RealSlider(TextPtr LabelSource, DoubleSourcePtr ValueSource);

	virtual double GetValue() const {
		return Value->GetValue();
	}

	virtual void SetValue(double newValue) {
		Value->SetValue(newValue);
		ValueWidget::NotifyValueModified();
	}

	virtual bool GetIsEnabled() const override {
		return Widget::GetIsEnabled() && Value->IsEditable();
	}

	virtual Vector2d GetUIRange() const {
		return Value->GetUIRange();
	}

	virtual Vector2d GetClampRange() const {
		return Value->GetClampRange();
	}

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

protected:
	DoubleSourcePtr Value;
	TextPtr Label;
};
typedef std::shared_ptr<RealSlider> RealSliderPtr;

}