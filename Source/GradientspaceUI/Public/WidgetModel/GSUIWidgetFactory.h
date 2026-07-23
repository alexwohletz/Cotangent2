// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "Math/GSVector4.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUIWidgetBuilder.h"

// required for enum-type templates
#include "WidgetModel/GSUIEnumSource.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIEnumButtonSet.h"

// required for ToggleButtonSet item struct
#include "WidgetModel/GSUIToggleButtonSet.h"

namespace GS
{
	class Checkbox;
	class ToggleButton;
	class IntSlider;	class RealSlider;
	class TextEntry;
	class PromptEntry;
	class IntTextEntry;	class RealTextEntry;
	class TextView;
	class ActionButton;
	class ColorPicker;
}


namespace GS::WidgetFactory
{

GRADIENTSPACEUI_API WidgetBuilder<GS::Checkbox> Checkbox(
	const std::string& Label,
	bool* BoolPointer,
	std::function<bool()> IsEditableFunc = nullptr);

GRADIENTSPACEUI_API WidgetBuilder<GS::ToggleButton> ToggleButton(
	const std::string& Label,
	bool* BoolPointer,
	std::function<bool()> IsEditableFunc = nullptr);


GRADIENTSPACEUI_API WidgetBuilder<GS::ToggleButtonSet> ToggleButtonSet(
	const std::string& Label,
	const std::vector<GS::ToggleButtonSetItem>& Items,
	std::function<bool()> IsEditableFunc = nullptr);


GRADIENTSPACEUI_API WidgetBuilder<GS::RealSlider> SliderDouble(
	const std::string& Label,
	double* DoublePointer,
	Vector2d SliderRange,
	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc = nullptr);

GRADIENTSPACEUI_API WidgetBuilder<GS::RealSlider> SliderDouble(
	const std::string& Label,
	std::function<double()> getValueFunc,
	std::function<void(double)> setValueFunc,
	Vector2d SliderRange,
	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc = nullptr);


GRADIENTSPACEUI_API WidgetBuilder<GS::RealTextEntry> TextEntryDouble(
	const std::string& Label,
	double* DoublePointer,
	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc = nullptr);

GRADIENTSPACEUI_API WidgetBuilder<GS::RealTextEntry> TextEntryDouble(
	const std::string& Label,
	std::function<double()> getValueFunc,
	std::function<void(double)> setValueFunc,
	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc = nullptr);

GRADIENTSPACEUI_API WidgetBuilder<GS::RealSlider> SliderFloat(
	const std::string& Label,
	float* FloatPointer,
	Vector2d SliderRange,
	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc = nullptr);




GRADIENTSPACEUI_API WidgetBuilder<GS::IntTextEntry> TextEntryInt(
	const std::string& Label,
	int* IntPointer,
	Vector2i ClampRange,
	std::function<bool()> IsEditableFunc = nullptr);

GRADIENTSPACEUI_API WidgetBuilder<GS::IntTextEntry> TextEntryInt(
	const std::string& Label,
	std::function<int()> getValueFunc,
	std::function<void(int)> setValueFunc,
	Vector2i ClampRange,
	std::function<bool()> IsEditableFunc = nullptr);

GRADIENTSPACEUI_API WidgetBuilder<GS::IntSlider> SliderInt32(
	const std::string& Label,
	int32_t* Int32Pointer,
	Vector2i SliderRange, Vector2i ClampRange,
	std::function<bool()> IsEditableFunc = nullptr);

GRADIENTSPACEUI_API WidgetBuilder<GS::IntSlider> SliderInt32(
	const std::string& Label,
	std::function<int32_t()> getValueFunc,
	std::function<void(int32_t)> setValueFunc,
	Vector2i SliderRange, Vector2i ClampRange,
	std::function<bool()> IsEditableFunc = nullptr);



GRADIENTSPACEUI_API ValueWidgetBuilder<GS::EnumComboSelector> EnumDropDown(
	const std::string& Label,
	std::function<int(void)> getEnumValueFunc,
	std::function<void(int)> setEnumValueFunc,
	const std::vector<GS::EnumSource::EnumValueText>& EnumValues,
	std::function<bool()> IsEditableFunc = nullptr);

template<typename EnumType>
ValueWidgetBuilder<GS::EnumComboSelector> EnumDropDown(
	const std::string& Label,
	std::function<EnumType(void)> getEnumValueFunc,
	std::function<void(EnumType)> setEnumValueFunc,
	const std::vector<GS::EnumSource::EnumValueText>& EnumValues,
	std::function<bool()> IsEditableFunc = nullptr);

template<typename EnumType>
ValueWidgetBuilder<GS::EnumComboSelector> EnumDropDown(
	const std::string& Label,
	EnumType* PropertySetEnumValuePtr,
	const std::vector<GS::EnumSource::EnumValueText>& EnumValues,
	std::function<bool()> IsEditableFunc = nullptr);



GRADIENTSPACEUI_API ValueWidgetBuilder<GS::EnumButtonSet> EnumButtonSet(
	const std::string& Label,
	std::function<int(void)> getEnumValueFunc,
	std::function<void(int)> setEnumValueFunc,
	const std::vector<GS::EnumSource::EnumValueText>& EnumValues,
	std::function<bool()> IsEditableFunc = nullptr);

template<typename EnumType>
ValueWidgetBuilder<GS::EnumButtonSet> EnumButtonSet(
	const std::string& Label,
	EnumType* PropertySetEnumValuePtr,
	const std::vector<GS::EnumSource::EnumValueText>& EnumValues,
	std::function<bool()> IsEditableFunc = nullptr);


GRADIENTSPACEUI_API WidgetBuilder<GS::ColorPicker> ColorPicker(
	const std::string& Label,
	Vector4f* ColorPointer,
	Vector2d ClampRange = Vector2d(0.0, 1.0),
	std::function<bool()> IsEditableFunc = nullptr);

GRADIENTSPACEUI_API WidgetBuilder<GS::ColorPicker> ColorPicker(
	const std::string& Label,
	std::function<Vector4f()> getValueFunc,
	std::function<void(Vector4f)> setValueFunc,
	Vector2d ClampRange = Vector2d(0.0, 1.0),
	std::function<bool()> IsEditableFunc = nullptr);


GRADIENTSPACEUI_API WidgetBuilder<GS::ActionButton> ActionButton(
	const std::string& Label,
	std::function<void(void)> ActionFunc,
	std::function<bool()> CanExecuteFunc = nullptr);


GRADIENTSPACEUI_API WidgetBuilder<GS::TextEntry> TextEntry(
	const std::string& Label,
	std::function<std::string()> getValueFunc,
	std::function<void(std::string)> setValueFunc,
	std::function<bool()> IsEditableFunc = nullptr,
	bool bMultiLine = false);

GRADIENTSPACEUI_API WidgetBuilder<GS::PromptEntry> PromptEntry(
	const std::string& Label,
	std::function<std::string()> getValueFunc,
	std::function<void(std::string)> setValueFunc,
	std::function<bool()> IsEditableFunc = nullptr);

GRADIENTSPACEUI_API WidgetBuilder<GS::TextView> TextView(
	const std::string& Label,
	std::function<std::string()> getValueFunc,
	bool bMultiLine = false);

}




template<typename EnumType>
GS::ValueWidgetBuilder<GS::EnumComboSelector> GS::WidgetFactory::EnumDropDown(
	const std::string& Label,
	std::function<EnumType(void)> getEnumValueFunc,
	std::function<void(EnumType)> setEnumValueFunc,
	const std::vector<GS::EnumSource::EnumValueText>& EnumValues,
	std::function<bool()> IsEditableFunc)
{
	return GS::WidgetFactory::EnumDropDown(Label,
		[getEnumValueFunc]() { return (int)getEnumValueFunc(); },
		[setEnumValueFunc](int NewIndex) { setEnumValueFunc((EnumType)NewIndex); },
		EnumValues, IsEditableFunc);
}

template<typename EnumType>
GS::ValueWidgetBuilder<GS::EnumComboSelector> GS::WidgetFactory::EnumDropDown(
	const std::string& Label,
	EnumType* PropertySetEnumValuePtr,
	const std::vector<GS::EnumSource::EnumValueText>& EnumValues,
	std::function<bool()> IsEditableFunc)
{
	return GS::WidgetFactory::EnumDropDown(Label,
		[PropertySetEnumValuePtr]() { return (int)*PropertySetEnumValuePtr; },
		[PropertySetEnumValuePtr](int NewIndex) { *PropertySetEnumValuePtr = (EnumType)NewIndex; },
		EnumValues, IsEditableFunc);
}

template<typename EnumType>
GS::ValueWidgetBuilder<GS::EnumButtonSet> GS::WidgetFactory::EnumButtonSet(
	const std::string& Label,
	EnumType* PropertySetEnumValuePtr,
	const std::vector<GS::EnumSource::EnumValueText>& EnumValues,
	std::function<bool()> IsEditableFunc)
{
	return GS::WidgetFactory::EnumButtonSet(Label,
		[PropertySetEnumValuePtr]() { return (int)*PropertySetEnumValuePtr; },
		[PropertySetEnumValuePtr](int NewIndex) { *PropertySetEnumValuePtr = (EnumType)NewIndex; },
		EnumValues, IsEditableFunc);
}