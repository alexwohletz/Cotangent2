// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "Math/GSVector2.h"
#include "Math/GSVector4.h"
#include <functional>
#include <memory>

namespace GS
{


/**
 * Color3Source is a value-source for an RGB color stored as a Vector4f.
 * The W channel is carried along but is not edited by the source — it is
 * preserved on every SetValue. The clamp range is a single (min,max)
 * applied uniformly per-channel; default is (0,1) and a custom range can
 * be provided to support HDR colors.
 */
class GRADIENTSPACEUI_API Color3Source
{
public:

	inline void InitializeLocal(Vector4f initialValue,
		std::function<Vector2d()> getClampRangeFunc = nullptr,
		std::function<bool()> isEditableFunc = nullptr)
	{
		LocalValue = initialValue;
		get_value_func = [this]() { return LocalValue; };
		set_value_func = [this](Vector4f newValue) { LocalValue = newValue; };
		if (getClampRangeFunc)
			get_clamp_range_func = std::move(getClampRangeFunc);
		else
			get_clamp_range_func = []() { return Vector2d(0.0, 1.0); };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
	}

	inline void Initialize(
		std::function<Vector4f(void)> getValueFunc,
		std::function<void(Vector4f)> setValueFunc,
		std::function<Vector2d()> getClampRangeFunc = nullptr,
		std::function<bool()> isEditableFunc = nullptr)
	{
		get_value_func = std::move(getValueFunc);
		set_value_func = std::move(setValueFunc);
		if (getClampRangeFunc)
			get_clamp_range_func = std::move(getClampRangeFunc);
		else
			get_clamp_range_func = []() { return Vector2d(0.0, 1.0); };
		if (isEditableFunc)
			is_editable_func = std::move(isEditableFunc);
		LocalValue = get_value_func();
	}

	inline Vector4f GetValue() const {
		return get_value_func();
	}

	inline void SetValue(Vector4f NewValue) {
		Vector2d ClampRange = get_clamp_range_func();
		// only clamp/edit RGB; preserve W
		Vector4f Cur = get_value_func();
		NewValue.X = (float)GS::Clamp((double)NewValue.X, ClampRange.X, ClampRange.Y);
		NewValue.Y = (float)GS::Clamp((double)NewValue.Y, ClampRange.X, ClampRange.Y);
		NewValue.Z = (float)GS::Clamp((double)NewValue.Z, ClampRange.X, ClampRange.Y);
		NewValue.W = Cur.W;
		set_value_func(NewValue);
		LocalValue = get_value_func();
	}

	inline Vector2d GetClampRange() const {
		return get_clamp_range_func();
	}

	inline bool IsEditable() const {
		return (is_editable_func) ? is_editable_func() : true;
	}


protected:
	Vector4f LocalValue;

	std::function<Vector4f(void)> get_value_func;
	std::function<void(Vector4f)> set_value_func;
	std::function<Vector2d()> get_clamp_range_func;
	std::function<bool()> is_editable_func;
};
typedef std::shared_ptr<Color3Source> Color3SourcePtr;



}
