// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "Math/GSVector2.h"
#include "Math/GSIntVector2.h"
#include <functional>
#include <memory>

namespace GS
{

template<typename DataType>
class DatumSource
{
	static_assert(std::is_copy_assignable_v<DataType>, "DataType must be copy-assignable");

public:

	void InitializeLocal(DataType initialValue) {
		LocalValue = initialValue;
		get_value_func = [this]() { return LocalValue; };
		set_value_func = [this](DataType newValue) { LocalValue = newValue; };
	}

	void InitializeFromReference(DataType* externalValue) {
		LocalValue = *externalValue;
		get_value_func = [this, externalValue]() { return *externalValue; };
		set_value_func = [this, externalValue](DataType newValue) { *externalValue = newValue; };
	}

	void InitializeFromReference(
		DataType* externalValue,
		std::function<bool()> isEditableFunc = nullptr ) {
		LocalValue = *externalValue;
		get_value_func = [this, externalValue]() { return *externalValue; };
		set_value_func = [this, externalValue](DataType newValue) { *externalValue = newValue; };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
	}

	void Initialize(
		std::function<DataType(void)> getValueFunc,
		std::function<void(DataType)> setValueFunc,
		std::function<bool()> isEditableFunc = nullptr )
	{
		get_value_func = std::move(getValueFunc);
		set_value_func = std::move(setValueFunc);
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
		LocalValue = get_value_func();
	}

	DataType GetValue() const {
		return get_value_func();
	}

	void SetValue(DataType NewValue) {
		set_value_func(NewValue);
		LocalValue = get_value_func();
	}

	bool IsEditable() const {
		return (is_editable_func) ? is_editable_func() : true;
	}


protected:
	DataType LocalValue;

	std::function<DataType(void)> get_value_func;
	std::function<void(DataType)> set_value_func;
	std::function<bool()> is_editable_func;
};


};