// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "Math/GSVector4.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIActionSource.h"
#include "WidgetModel/GSUIText.h"
#include "Core/gs_debug.h"


namespace GS
{

class GRADIENTSPACEUI_API ActionButton : public Widget
{
public:
	ActionButton(const std::string& label, ActionSourcePtr ActionSource);
	ActionButton(TextPtr LabelSource, ActionSourcePtr ActionSource);

	virtual void Execute() {
		Action->Execute();
	}

	virtual bool GetIsEnabled() const override {
		return Widget::GetIsEnabled() && Action->CanExecute();
	}

	virtual const std::string& GetLabel() const {
		return Label->GetText();
	}

	//! Optional accessor for a dynamic button-fill color. The callback writes an RGBA
	//! tint into OutColor and returns true to request the tint, or returns false to fall
	//! through to the default theme color. Queried every draw, so the color can change
	//! frame-to-frame (e.g. to flag an in-progress async operation).
	void SetTintColorAccessor(std::function<bool(Vector4f&)> Accessor) {
		TintColorAccessor = std::move(Accessor);
	}
	bool QueryTintColor(Vector4f& OutColor) const {
		if (!TintColorAccessor) return false;
		return TintColorAccessor(OutColor);
	}

protected:
	ActionSourcePtr Action;
	TextPtr Label;
	std::function<bool(Vector4f&)> TintColorAccessor;
};

typedef std::shared_ptr<ActionButton> ActionButtonPtr;

}