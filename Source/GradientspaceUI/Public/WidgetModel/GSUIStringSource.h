// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include <functional>
#include <memory>
#include <String/>

namespace GS
{


class GRADIENTSPACEUI_API StringSource
{
public:

	inline void InitializeLocal(std::string initialValue,
		std::function<bool()> isEditableFunc = nullptr) 
	{
		LocalValue = initialValue;
		get_value_func = [this]() { return LocalValue; };
		set_value_func = [this](std::string newValue) { LocalValue = newValue; };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
	}

	inline void Initialize(
		std::function<std::string(void)> getValueFunc,
		std::function<void(std::string)> setValueFunc,
		std::function<bool()> isEditableFunc = nullptr)
	{
		get_value_func = std::move(getValueFunc);
		set_value_func = std::move(setValueFunc);
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
		LocalValue = get_value_func();
	}

	inline std::string GetValue() const {
		return get_value_func();
	}

	inline void SetValue(const std::string& NewValue) {
		set_value_func(NewValue);
		LocalValue = get_value_func();
	}


	inline bool IsEditable() const {
		return (is_editable_func) ? is_editable_func() : true;
	}


protected:
	std::string LocalValue;

	std::function<std::string(void)> get_value_func;
	std::function<void(std::string)> set_value_func;
	std::function<bool()> is_editable_func;
};
typedef std::shared_ptr<StringSource> StringSourcePtr;



}