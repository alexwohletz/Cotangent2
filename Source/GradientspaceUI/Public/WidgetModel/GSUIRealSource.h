// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "Math/GSVector2.h"
#include "Math/GSIntVector2.h"
#include <functional>
#include <memory>

namespace GS
{


class GRADIENTSPACEUI_API DoubleSource
{
public:

	inline void InitializeLocal(double initialValue,
		std::function<Vector2d(bool)> getValidRangeFunc = nullptr,
		std::function<bool()> isEditableFunc = nullptr) 
	{
		LocalValue = initialValue;
		get_value_func = [this]() { return LocalValue; };
		set_value_func = [this](double newValue) { LocalValue = newValue; };
		if (getValidRangeFunc)
			get_valid_range_func = std::move(getValidRangeFunc);
		else
			get_valid_range_func = [](bool) { return Vector2d(-GS::Mathf::SafeMaxExtent(), GS::Mathf::SafeMaxExtent()); };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
	}

	inline void InitializeFromReference(double* externalValue,
		std::function<Vector2d(bool)> getValidRangeFunc = nullptr,
		std::function<bool()> isEditableFunc = nullptr ) 
	{
		get_value_func = [this, externalValue]() { return *externalValue; };
		set_value_func = [this, externalValue](double newValue) { *externalValue = newValue; };
		if (getValidRangeFunc)
			get_valid_range_func = std::move(getValidRangeFunc);
		else
			get_valid_range_func = [](bool) { return Vector2d(-GS::Mathf::SafeMaxExtent(), GS::Mathf::SafeMaxExtent()); };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
		LocalValue = *externalValue;
	}

	inline void Initialize(
		std::function<double(void)> getValueFunc,
		std::function<void(double)> setValueFunc,
		std::function<Vector2d(bool)> getValidRangeFunc,
		std::function<bool()> isEditableFunc = nullptr)
	{
		get_value_func = std::move(getValueFunc);
		set_value_func = std::move(setValueFunc);
		get_valid_range_func = std::move(getValidRangeFunc);
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
		LocalValue = get_value_func();
	}

	inline double GetValue() const {
		return get_value_func();
	}

	inline void SetValue(double NewValue) {
		Vector2d ValidInterval = get_valid_range_func(false);
		NewValue = GS::Clamp(NewValue, ValidInterval.X, ValidInterval.Y);
		set_value_func(NewValue);
		LocalValue = get_value_func();
	}

	inline Vector2d GetUIRange() const {
		return get_valid_range_func(true);
	}

	inline Vector2d GetClampRange() const {
		return get_valid_range_func(false); 
	}

	inline bool IsEditable() const {
		return (is_editable_func) ? is_editable_func() : true;
	}


protected:
	double LocalValue;

	std::function<double(void)> get_value_func;
	std::function<void(double)> set_value_func;
	std::function<Vector2d(bool bUIRange)> get_valid_range_func;
	std::function<bool()> is_editable_func;
};
typedef std::shared_ptr<DoubleSource> DoubleSourcePtr;



}