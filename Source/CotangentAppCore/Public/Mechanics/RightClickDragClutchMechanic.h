#pragma once

#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "BaseBehaviors/ClickDragBehavior.h"
#include "Mechanics/MechanicInterfaces.h"

#include "RightClickDragClutchMechanic.generated.h"

UCLASS()
class URightClickDragClutchMechanic : public UObject, 
	public IClickDragBehaviorTarget, public IHoverBehaviorTarget
{
	GENERATED_BODY()
public:

	enum class EClutchModifier
	{
		Ctrl = 1,
		Shift = 2
	};

	void Setup(IBehaviorRegistrar* Register, EClutchModifier Modifier);
	void Setup(IBehaviorRegistrar* Register, TFunction<bool(const FInputDeviceState&)>  ModifierTestFunc);

	TFunction<bool()> EnableClutchFilterFunc = []() { return true; };
	TFunction<void(bool bIsEnd)> OnChangeClutchState;
	TFunction<void(float)> OnClutchDelta;
	TFunction<void(float, float)> OnClutchDelta2D;

	bool bCaptureModifierDown = false;
	FInputDeviceRay MouseDownPos;
	FInputDeviceRay LastMousePos;
	float LastDelta = 0;

	// IClickDragBehaviorTarget implementation
	virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay& PressPos) override;
	virtual void OnClickPress(const FInputDeviceRay& PressPos) override;
	virtual void OnClickDrag(const FInputDeviceRay& DragPos) override;
	virtual void OnClickRelease(const FInputDeviceRay& ReleasePos) override;
	virtual void OnTerminateDragSequence() override;
	virtual void OnUpdateModifierState(int ModifierID, bool bIsOn) override;

	// IHoverBehaviorTarget implementation
	// have to implement this to get hover OnUpdateModifierState events
	virtual FInputRayHit BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos) override { return FInputRayHit(); }
	virtual void OnBeginHover(const FInputDeviceRay& DevicePos) override {}
	virtual bool OnUpdateHover(const FInputDeviceRay& DevicePos) override { return false; }
	virtual void OnEndHover() override {}
};