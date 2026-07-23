// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "Math/GSVector4.h"
#include "WidgetModel/GSUIText.h"

#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"

#include <functional>
#include <memory>
#include <string>

// Shared UI animation helpers for "in-flight async action" buttons (e.g. the diffusion
// Generate buttons in the AI Project Edit and Feature Eraser tools). Centralizing the
// timing / pulse / color here means tweaking the look propagates to every call site.

namespace GS
{
namespace UIAnim
{
	// --- Tunable look-and-feel constants for the busy-button animation ---

	// Label cycles 1..MaxDots trailing dots, advancing DotsPerSecond steps each second.
	constexpr double BusyDotsPerSecond = 2.0;
	constexpr int    BusyMaxDots = 3;

	// "Breathing" tint: a slow brightness sinusoid over a base orange.
	constexpr double BusyPulseHz = 0.7;                  // pulse frequency
	constexpr float  BusyPulseBase = 0.875f;             // mid brightness
	constexpr float  BusyPulseAmplitude = 0.125f;        // +/- swing => [0.75, 1.0]
	constexpr float  BusyTintR = 0.95f;
	constexpr float  BusyTintG = 0.55f;
	constexpr float  BusyTintB = 0.10f;


	//! Orange "breathing" tint for an in-flight async action button at time Now (seconds).
	inline Vector4f BusyPulseColor(double Now)
	{
		const float Pulse = BusyPulseBase +
			BusyPulseAmplitude * (float)FMath::Sin(Now * 2.0 * PI * BusyPulseHz);
		return Vector4f(BusyTintR * Pulse, BusyTintG * Pulse, BusyTintB * Pulse, 1.0f);
	}


	//! Build an ActionButton tint-color accessor that pulses orange while IsBusy() returns
	//! true, and falls through to the default theme color otherwise. Queried every draw.
	inline std::function<bool(Vector4f&)> MakeBusyPulseTint(std::function<bool()> IsBusy)
	{
		return [IsBusy = std::move(IsBusy)](Vector4f& OutColor) -> bool {
			if (!IsBusy()) return false;
			OutColor = BusyPulseColor(FPlatformTime::Seconds());
			return true;
		};
	}


	//! Build a TextAccessor whose text animates "<BusyVerb>." with 1..BusyMaxDots cycling
	//! dots while IsBusy() returns true, and reads IdleLabel otherwise. Suitable as the
	//! label source for an ActionButton.
	inline TextPtr MakeBusyLabel(std::string IdleLabel, std::string BusyVerb,
		std::function<bool()> IsBusy)
	{
		auto Storage = std::make_shared<std::string>(IdleLabel);
		auto Accessor = std::make_shared<TextAccessor>();
		Accessor->Initialize(
			[Storage, Idle = std::move(IdleLabel), Verb = std::move(BusyVerb),
			 IsBusy = std::move(IsBusy)]() -> const std::string& {
				if (IsBusy()) {
					const double Now = FPlatformTime::Seconds();
					const int Dots = ((int)(Now * BusyDotsPerSecond)) % BusyMaxDots + 1;
					Storage->assign(Verb);
					Storage->append(Dots, '.');
				} else if (*Storage != Idle) {
					Storage->assign(Idle);
				}
				return *Storage;
			});
		return Accessor;
	}

}  // namespace UIAnim
}  // namespace GS
