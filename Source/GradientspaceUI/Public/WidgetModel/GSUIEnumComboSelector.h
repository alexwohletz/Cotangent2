// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIEnumSource.h"
#include "WidgetModel/GSUIText.h"
#include "Core/gs_debug.h"


namespace GS
{

class GRADIENTSPACEUI_API EnumComboSelector : public ValueWidget
{
public:
	EnumComboSelector(const std::string& label, EnumSourcePtr ValueSource);
	EnumComboSelector(TextPtr LabelSource, EnumSourcePtr ValueSource);

	virtual int GetIndex() const {
		return EnumValue->GetValue();
	}

	virtual void SetIndex(int newValue) {
		EnumValue->SetValue(newValue);
		ValueWidget::NotifyValueModified();
	}

	virtual bool GetIsEnabled() const override {
		return Widget::GetIsEnabled() && EnumValue->IsEditable();
	}

	virtual int GetNumIndices() const {
		return EnumValue->GetNumValues();
	}

	virtual std::pair<int, const std::string> GetIndexInfo(int Index) const {
		const EnumSource::EnumValueText& text = EnumValue->GetValueText(Index);
		return std::pair<int, const std::string>(text.Value, text.Text);
	}	

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

protected:
	EnumSourcePtr EnumValue;
	TextPtr Label;
};
typedef std::shared_ptr<EnumComboSelector> EnumComboSelectorPtr;

}