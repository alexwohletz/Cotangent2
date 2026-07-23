// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIWidgetFactory.h"

#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIToggleButton.h"
#include "WidgetModel/GSUIToggleButtonSet.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntTextEntry.h"
#include "WidgetModel/GSUIRealTextEntry.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIEnumButtonSet.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIColorPicker.h"
#include "WidgetModel/GSUITextEntry.h"
#include "WidgetModel/GSUIPromptEntry.h"
#include "WidgetModel/GSUITextView.h"

using namespace GS;
using namespace GS::WidgetFactory;

WidgetBuilder<GS::Checkbox> GS::WidgetFactory::Checkbox(
	const std::string& Label,
	bool* BoolPointer,
	std::function<bool()> IsEditableFunc)
{
	BoolSourcePtr boolSource = std::make_shared<GS::BoolSource>();
	boolSource->InitializeFromReference(BoolPointer,
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr);
	CheckboxPtr widget = std::make_shared<GS::Checkbox>(Label, boolSource);
	return WidgetBuilder(widget);
}


WidgetBuilder<GS::ToggleButton> GS::WidgetFactory::ToggleButton(
	const std::string& Label,
	bool* BoolPointer,
	std::function<bool()> IsEditableFunc)
{
	BoolSourcePtr boolSource = std::make_shared<GS::BoolSource>();
	boolSource->InitializeFromReference(BoolPointer,
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr);
	ToggleButtonPtr widget = std::make_shared<GS::ToggleButton>(Label, boolSource);
	return WidgetBuilder(widget);
}


WidgetBuilder<GS::ToggleButtonSet> GS::WidgetFactory::ToggleButtonSet(
	const std::string& Label,
	const std::vector<GS::ToggleButtonSetItem>& Items,
	std::function<bool()> IsEditableFunc)
{
	ToggleButtonSetPtr widget = std::make_shared<GS::ToggleButtonSet>(Label);
	for (const GS::ToggleButtonSetItem& Item : Items)
	{
		BoolSourcePtr boolSource = std::make_shared<GS::BoolSource>();
		boolSource->InitializeFromReference(Item.BoolPointer,
			(Item.IsEditableFunc) ? Item.IsEditableFunc : nullptr);
		widget->AddToggle(Item.Label, boolSource, Item.Tooltip);
	}
	if (IsEditableFunc)
		widget->SetIsEditableFunc(std::move(IsEditableFunc));
	return WidgetBuilder(widget);
}


WidgetBuilder<GS::RealSlider> GS::WidgetFactory::SliderDouble(
	const std::string& Label,
	double* DoublePointer,
	Vector2d SliderRange,	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc)
{
	DoubleSourcePtr valueSource = std::make_shared<GS::DoubleSource>();
	valueSource->InitializeFromReference(DoublePointer,
		[SliderRange, ClampRange](bool bUI) { return (bUI) ? SliderRange : ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);
	RealSliderPtr widget = std::make_shared<GS::RealSlider>(Label, valueSource);
	return WidgetBuilder(widget);
}

WidgetBuilder<GS::RealSlider> GS::WidgetFactory::SliderDouble(
	const std::string& Label,
	std::function<double()> getValueFunc,
	std::function<void(double)> setValueFunc,
	Vector2d SliderRange,
	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc)
{
	DoubleSourcePtr valueSource = std::make_shared<GS::DoubleSource>();
	valueSource->Initialize(
		std::move(getValueFunc),
		std::move(setValueFunc),
		[SliderRange, ClampRange](bool bUI) { return (bUI) ? SliderRange : ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);
	RealSliderPtr widget = std::make_shared<GS::RealSlider>(Label, valueSource);
	return WidgetBuilder(widget);
}




WidgetBuilder<GS::RealTextEntry> GS::WidgetFactory::TextEntryDouble(
	const std::string& Label,
	double* DoublePointer,
	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc)
{
	DoubleSourcePtr valueSource = std::make_shared<GS::DoubleSource>();
	valueSource->InitializeFromReference(DoublePointer,
		[ClampRange](bool bUI) { return ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);
	RealTextEntryPtr widget = std::make_shared<GS::RealTextEntry>(Label, valueSource);
	return WidgetBuilder(widget);
}

WidgetBuilder<GS::RealTextEntry> GS::WidgetFactory::TextEntryDouble(
	const std::string& Label,
	std::function<double()> getValueFunc,
	std::function<void(double)> setValueFunc,
	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc)
{
	DoubleSourcePtr valueSource = std::make_shared<GS::DoubleSource>();
	valueSource->Initialize(
		std::move(getValueFunc),
		std::move(setValueFunc),
		[ClampRange](bool bUI) { return ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);
	RealTextEntryPtr widget = std::make_shared<GS::RealTextEntry>(Label, valueSource);
	return WidgetBuilder(widget);
}



WidgetBuilder<GS::RealSlider> GS::WidgetFactory::SliderFloat(
	const std::string& Label,
	float* FloatPointer,
	Vector2d SliderRange,	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc)
{
	DoubleSourcePtr valueSource = std::make_shared<GS::DoubleSource>();
	valueSource->Initialize(
		[FloatPointer]() { return (float)*FloatPointer; },
		[FloatPointer](double newValue) { *FloatPointer = (float)newValue; },
		[SliderRange, ClampRange](bool bUI) { return (bUI) ? SliderRange : ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);
	RealSliderPtr widget = std::make_shared<GS::RealSlider>(Label, valueSource);
	return WidgetBuilder(widget);
}




WidgetBuilder<GS::IntTextEntry> GS::WidgetFactory::TextEntryInt(
	const std::string& Label,
	int* IntPointer,
	Vector2i ClampRange,
	std::function<bool()> IsEditableFunc)
{
	Int32SourcePtr valueSource = std::make_shared<GS::Int32Source>();
	valueSource->InitializeFromReference(IntPointer,
		[ClampRange](bool bUI) { return ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);
	IntTextEntryPtr widget = std::make_shared<GS::IntTextEntry>(Label, valueSource);
	return WidgetBuilder(widget);
}

WidgetBuilder<GS::IntTextEntry> GS::WidgetFactory::TextEntryInt(
	const std::string& Label,
	std::function<int()> getValueFunc,
	std::function<void(int)> setValueFunc,
	Vector2i ClampRange,
	std::function<bool()> IsEditableFunc)
{
	Int32SourcePtr valueSource = std::make_shared<GS::Int32Source>();
	valueSource->Initialize(
		std::move(getValueFunc),
		std::move(setValueFunc),
		[ClampRange](bool bUI) { return ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);
	IntTextEntryPtr widget = std::make_shared<GS::IntTextEntry>(Label, valueSource);
	return WidgetBuilder(widget);
}




WidgetBuilder<GS::IntSlider> GS::WidgetFactory::SliderInt32(
	const std::string& Label,
	int32_t* Int32Pointer,
	Vector2i SliderRange,	Vector2i ClampRange,
	std::function<bool()> IsEditableFunc)
{
	Int32SourcePtr valueSource = std::make_shared<GS::Int32Source>();
	valueSource->InitializeFromReference(Int32Pointer,
		[SliderRange, ClampRange](bool bUI) { return (bUI) ? SliderRange : ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);

	IntSliderPtr widget = std::make_shared<GS::IntSlider>(Label, valueSource);
	return WidgetBuilder(widget);
}

WidgetBuilder<GS::IntSlider> GS::WidgetFactory::SliderInt32(
	const std::string& Label,
	std::function<int32_t()> getValueFunc,
	std::function<void(int32_t)> setValueFunc,
	Vector2i SliderRange,	Vector2i ClampRange,
	std::function<bool()> IsEditableFunc)
{
	Int32SourcePtr valueSource = std::make_shared<GS::Int32Source>();
	valueSource->Initialize(
		std::move(getValueFunc),
		std::move(setValueFunc),
		[SliderRange, ClampRange](bool bUI) { return (bUI) ? SliderRange : ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);

	IntSliderPtr widget = std::make_shared<GS::IntSlider>(Label, valueSource);
	return WidgetBuilder(widget);
}


// Note currently EnumComboSelector assumes integer values are linear 0-N,
// and so InlineEnumSource does mapping between indices and real values
ValueWidgetBuilder<GS::EnumComboSelector> GS::WidgetFactory::EnumDropDown(
	const std::string& Label,
	std::function<int(void)> getEnumValueFunc,
	std::function<void(int)> setEnumValueFunc,
	const std::vector<GS::EnumSource::EnumValueText>& EnumValues,
	std::function<bool()> IsEditableFunc)
{
	InlineEnumSourcePtr enumSource = std::make_shared<GS::InlineEnumSource>();
	for (int j = 0; j < EnumValues.size(); ++j)
		enumSource->AddEnumValue(EnumValues[j]);

	enumSource->Initialize(
		getEnumValueFunc, setEnumValueFunc,
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);

	EnumComboSelectorPtr widget = std::make_shared<GS::EnumComboSelector>(Label, enumSource);
	return ValueWidgetBuilder(widget);
}

// Note currently EnumButtonSet assumes integer values are linear 0-N,
// and so InlineEnumSource does mapping between indices and real values
ValueWidgetBuilder<GS::EnumButtonSet> GS::WidgetFactory::EnumButtonSet(
	const std::string& Label,
	std::function<int(void)> getEnumValueFunc,
	std::function<void(int)> setEnumValueFunc,
	const std::vector<GS::EnumSource::EnumValueText>& EnumValues,
	std::function<bool()> IsEditableFunc)
{
	InlineEnumSourcePtr enumSource = std::make_shared<GS::InlineEnumSource>();
	for (int j = 0; j < EnumValues.size(); ++j)
		enumSource->AddEnumValue(EnumValues[j]);

	enumSource->Initialize(
		getEnumValueFunc, setEnumValueFunc,
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);

	EnumButtonSetPtr widget = std::make_shared<GS::EnumButtonSet>(Label, enumSource);
	return ValueWidgetBuilder(widget);
}



WidgetBuilder<GS::ColorPicker> GS::WidgetFactory::ColorPicker(
	const std::string& Label,
	Vector4f* ColorPointer,
	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc)
{
	Color3SourcePtr valueSource = std::make_shared<GS::Color3Source>();
	valueSource->Initialize(
		[ColorPointer]() { return *ColorPointer; },
		[ColorPointer](Vector4f newValue) { *ColorPointer = newValue; },
		[ClampRange]() { return ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);
	ColorPickerPtr widget = std::make_shared<GS::ColorPicker>(Label, valueSource);
	return WidgetBuilder(widget);
}

WidgetBuilder<GS::ColorPicker> GS::WidgetFactory::ColorPicker(
	const std::string& Label,
	std::function<Vector4f()> getValueFunc,
	std::function<void(Vector4f)> setValueFunc,
	Vector2d ClampRange,
	std::function<bool()> IsEditableFunc)
{
	Color3SourcePtr valueSource = std::make_shared<GS::Color3Source>();
	valueSource->Initialize(
		std::move(getValueFunc),
		std::move(setValueFunc),
		[ClampRange]() { return ClampRange; },
		(IsEditableFunc) ? std::move(IsEditableFunc) : nullptr
	);
	ColorPickerPtr widget = std::make_shared<GS::ColorPicker>(Label, valueSource);
	return WidgetBuilder(widget);
}


WidgetBuilder<GS::ActionButton> GS::WidgetFactory::ActionButton(
	const std::string& Label,
	std::function<void(void)> ActionFunc,
	std::function<bool()> CanExecuteFunc)
{
	ActionSourcePtr actionSource =
		ActionSource::MakeAction(std::move(ActionFunc), std::move(CanExecuteFunc));

	GS::ActionButtonPtr widget = std::make_shared<GS::ActionButton>(Label, actionSource);
	return WidgetBuilder(widget);
}


WidgetBuilder<GS::TextEntry> GS::WidgetFactory::TextEntry(
	const std::string& Label,
	std::function<std::string()> getValueFunc,
	std::function<void(std::string)> setValueFunc,
	std::function<bool()> IsEditableFunc,
	bool bMultiLine)
{
	StringSourcePtr stringSource = std::make_shared<StringSource>();
	stringSource->Initialize(getValueFunc, setValueFunc, IsEditableFunc);

	GS::TextEntryPtr widget = std::make_shared<GS::TextEntry>(Label, stringSource);
	if (bMultiLine)
		widget->SetEnableMultiLine(true);
	return WidgetBuilder(widget);
}


WidgetBuilder<GS::PromptEntry> GS::WidgetFactory::PromptEntry(
	const std::string& Label,
	std::function<std::string()> getValueFunc,
	std::function<void(std::string)> setValueFunc,
	std::function<bool()> IsEditableFunc)
{
	StringSourcePtr stringSource = std::make_shared<StringSource>();
	stringSource->Initialize(getValueFunc, setValueFunc, IsEditableFunc);

	GS::PromptEntryPtr widget = std::make_shared<GS::PromptEntry>(Label, stringSource);
	return WidgetBuilder(widget);
}


WidgetBuilder<GS::TextView> GS::WidgetFactory::TextView(
	const std::string& Label,
	std::function<std::string()> getValueFunc,
	bool bMultiLine)
{
	StringSourcePtr stringSource = std::make_shared<StringSource>();
	stringSource->Initialize(getValueFunc, [](std::string) {});

	GS::TextViewPtr widget = std::make_shared<GS::TextView>(Label, stringSource);
	if (bMultiLine)
		widget->SetEnableMultiLine(true);
	return WidgetBuilder(widget);
}