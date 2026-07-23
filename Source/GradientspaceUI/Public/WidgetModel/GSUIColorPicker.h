// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIColor3Source.h"
#include "WidgetModel/GSUIText.h"
#include "Core/gs_debug.h"


namespace GS
{

class GRADIENTSPACEUI_API ColorPicker : public ValueWidget
{
public:
	ColorPicker(const std::string& label);
	ColorPicker(const std::string& label, Color3SourcePtr ValueSource);
	ColorPicker(TextPtr LabelSource, Color3SourcePtr ValueSource);

	virtual Vector4f GetValue() const {
		return Value->GetValue();
	}

	virtual void SetValue(Vector4f newValue) {
		Value->SetValue(newValue);
		ValueWidget::NotifyValueModified();
	}

	virtual bool GetIsEnabled() const override {
		return Widget::GetIsEnabled() && Value->IsEditable();
	}

	virtual Vector2d GetClampRange() const {
		return Value->GetClampRange();
	}

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

protected:
	Color3SourcePtr Value;
	TextPtr Label;
};
typedef std::shared_ptr<ColorPicker> ColorPickerPtr;

}
