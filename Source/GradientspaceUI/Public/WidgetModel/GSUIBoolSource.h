// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "Math/GSVector2.h"
#include "Math/GSIntVector2.h"
#include <functional>
#include <memory>

namespace GS
{

class GRADIENTSPACEUI_API BoolSource
{
public:

	void InitializeLocal(bool initialValue,
		std::function<bool()> isEditableFunc = nullptr)
	{
		LocalValue = initialValue;
		get_value_func = [this]() { return LocalValue; };
		set_value_func = [this](bool newValue) { LocalValue = newValue; };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
	}

	void InitializeFromReference(
		bool* externalValue,
		std::function<bool()> isEditableFunc ) 
	{
		LocalValue = *externalValue;
		get_value_func = [this, externalValue]() { return *externalValue; };
		set_value_func = [this, externalValue](bool newValue) { *externalValue = newValue; };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
	}

	void Initialize(
		std::function<bool(void)> getValueFunc,
		std::function<void(bool)> setValueFunc,
		std::function<bool()> isEditableFunc = nullptr)
	{
		get_value_func = std::move(getValueFunc);
		set_value_func = std::move(setValueFunc);
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
		LocalValue = get_value_func();
	}

	bool GetValue() const {
		return get_value_func();
	}

	void SetValue(bool NewValue) {
		set_value_func(NewValue);
		LocalValue = get_value_func();
	}

	bool IsEditable() const {
		return (is_editable_func) ? is_editable_func() : true;
	}


protected:
	bool LocalValue;

	std::function<bool(void)> get_value_func;
	std::function<void(bool)> set_value_func;
	std::function<bool()> is_editable_func;
};
typedef std::shared_ptr<BoolSource> BoolSourcePtr;


};