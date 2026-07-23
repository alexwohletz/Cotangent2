// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "Math/GSVector2.h"
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace GS
{


/// <summary>
/// Enumsource is an adapter to an external enum-like integer.
/// </summary>
class EnumSource
{
public:
	virtual ~EnumSource() {}

	struct EnumValueText
	{
		int Value;
		std::string Text;
		std::string Tooltip;
	};

	virtual void Initialize(
		std::function<int(void)> getValueFunc,
		std::function<void(int)> setValueFunc,
		std::function<int()> getNumValuesFunc,
		std::function<EnumValueText(int)> getValueTextFunc,
		std::function<bool()> isEditableFunc = nullptr )
	{
		get_value_func = std::move(getValueFunc);
		set_value_func = std::move(setValueFunc);
		get_num_values_func = std::move(getNumValuesFunc);
		get_value_text_func = std::move(getValueTextFunc);
		if (is_editable_func)
			is_editable_func = std::move(isEditableFunc);
	}

	virtual int GetValue() const {
		return get_value_func();
	}

	virtual void SetValue(int NewValue) {
		set_value_func(NewValue);
	}

	virtual int GetNumValues() const {
		return get_num_values_func();
	}

	virtual EnumValueText GetValueText(int ValueIndex) const {
		return get_value_text_func(ValueIndex);
	}

	virtual bool IsEditable() const {
		return (is_editable_func) ? is_editable_func() : true;
	}

protected:
	std::function<int(void)> get_value_func;
	std::function<void(int)> set_value_func;
	std::function<int(void)> get_num_values_func;
	std::function<EnumValueText(int)> get_value_text_func;
	std::function<bool()> is_editable_func;
};
typedef std::shared_ptr<EnumSource> EnumSourcePtr;


/// <summary>
/// InlineEnumSource stores (value/text) pairs internally and maps 
/// linear EnumSource index to external value
/// </summary>
class InlineEnumSource : public EnumSource
{
public:
	virtual void AddEnumValue(int Value, const std::string& Text) {
		int idx = Values.size();
		Values.push_back(EnumValueText{ Value, Text });
		ValueToIndex.insert({ Value, idx });
	}
	virtual void AddEnumValue(const EnumValueText& ValueText) {
		int idx = Values.size();
		Values.push_back(ValueText);
		ValueToIndex.insert({ ValueText.Value, idx });
	}

	virtual void InitializeFromReference(int* externalValue, 
		std::function<bool()> isEditableFunc = nullptr)
	{
		get_value_func = [this, externalValue]() { 
			auto found = ValueToIndex.find(*externalValue);
			return (found != ValueToIndex.end()) ? found->second : Values[0].Value;
		};
		set_value_func = [this, externalValue](int newIndex) { 
			*externalValue = Values[newIndex].Value;
		};
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
		initialize_inline();
	}

	virtual void Initialize(
		std::function<int(void)> getValueFunc,
		std::function<void(int)> setValueFunc,
		std::function<bool()> isEditableFunc = nullptr)
	{
		get_value_func = [this, getValueFunc]() {
			int cur_value = getValueFunc();
			auto found = ValueToIndex.find(cur_value);
			return (found != ValueToIndex.end()) ? found->second : Values[0].Value;
		};
		set_value_func = [this, setValueFunc](int newIndex) {
			setValueFunc( Values[newIndex].Value );
		};
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
		initialize_inline();
	}


	// have to overload this to avoid C4263 error...
	virtual void Initialize(
		std::function<int(void)> getValueFunc,
		std::function<void(int)> setValueFunc,
		std::function<int()> getNumValuesFunc,
		std::function<EnumValueText(int)> getValueTextFunc,
		std::function<bool()> isEditableFunc = nullptr ) override
	{
		this->Initialize( std::move(getValueFunc), std::move(setValueFunc), 
			isEditableFunc ? std::move(isEditableFunc) : nullptr );
	}

protected:
	std::vector<EnumSource::EnumValueText> Values;
	std::unordered_map<int, int> ValueToIndex;		// often do not need this...could be smarter

	virtual void initialize_inline()
	{
		get_num_values_func = [this]() { return (int)Values.size(); };
		get_value_text_func = [this](int Index) { return Values[Index]; };
	}
};
typedef std::shared_ptr<InlineEnumSource> InlineEnumSourcePtr;



}