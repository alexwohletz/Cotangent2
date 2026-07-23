// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "Math/GSVector2.h"
#include "Math/GSIntVector2.h"
#include <functional>
#include <memory>

namespace GS
{

class GRADIENTSPACEUI_API Int32Source
{
public:

	inline void InitializeLocal(int32_t initialValue,
		std::function<Vector2i(bool)> getValidRangeFunc = nullptr,
		std::function<bool()> isEditableFunc = nullptr)
	{
		LocalValue = initialValue;
		get_value_func = [this]() { return LocalValue; };
		set_value_func = [this](int32_t newValue) { LocalValue = newValue; };
		if (getValidRangeFunc)
			get_valid_range_func = std::move(getValidRangeFunc);
		else
			get_valid_range_func = [](bool) { return Vector2i(-GS::Math32i::MaxValue(), GS::Math32i::MaxValue()); };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
	}

	inline void InitializeFromReference(int32_t* externalValue,
		std::function<Vector2i(bool)> getValidRangeFunc = nullptr,
		std::function<bool()> isEditableFunc = nullptr)
	{
		get_value_func = [this, externalValue]() { return *externalValue; };
		set_value_func = [this, externalValue](int32_t newValue) { *externalValue = newValue; };
		if (getValidRangeFunc)
			get_valid_range_func = std::move(getValidRangeFunc);
		else
			get_valid_range_func = [](bool) { return Vector2i(-GS::Math32i::MaxValue(), GS::Math32i::MaxValue()); };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
		LocalValue = *externalValue;
	}


	inline void Initialize(
		std::function<int32_t(void)> getValueFunc,
		std::function<void(int32_t)> setValueFunc,
		std::function<Vector2i(bool)> getValidRangeFunc = nullptr,
		std::function<bool()> isEditableFunc = nullptr)
	{
		get_value_func = std::move(getValueFunc);
		set_value_func = std::move(setValueFunc);
		if (getValidRangeFunc)
			get_valid_range_func = std::move(getValidRangeFunc);
		else
			get_valid_range_func = [](bool) { return Vector2i(-GS::Math32i::MaxValue(), GS::Math32i::MaxValue()); };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
		LocalValue = get_value_func();
	}


	inline int32_t GetValue() const {
		return get_value_func();
	}

	inline void SetValue(int32_t NewValue) {
		Vector2i ValidInterval = get_valid_range_func(false);
		NewValue = GS::Clamp(NewValue, ValidInterval.X, ValidInterval.Y);
		set_value_func(NewValue);
		LocalValue = get_value_func();
	}

	inline Vector2i GetUIRange() const {
		return get_valid_range_func(true);
	}

	inline Vector2i GetClampRange() const {
		return get_valid_range_func(false);
	}

	inline bool IsEditable() const {
		return (is_editable_func) ? is_editable_func() : true;
	}


protected:
	int32_t LocalValue;

	std::function<int32_t(void)> get_value_func;
	std::function<void(int32_t)> set_value_func;
	std::function<Vector2i(bool bUIRange)> get_valid_range_func;
	std::function<bool()> is_editable_func;
};
typedef std::shared_ptr<Int32Source> Int32SourcePtr;


}