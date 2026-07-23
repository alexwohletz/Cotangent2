#include "Mechanics/RightClickDragClutchMechanic.h"

#include "BaseBehaviors/MouseHoverBehavior.h"

namespace local
{
	static const int RightClickDragClutchMechanic_CaptureModifier = 2;
}


void URightClickDragClutchMechanic::Setup(IBehaviorRegistrar* Register, EClutchModifier Modifier)
{
	auto ClutchModifierFunc = (Modifier == EClutchModifier::Ctrl) ?
		FInputDeviceState::IsCtrlKeyDown : FInputDeviceState::IsShiftKeyDown;
	Setup(Register, ClutchModifierFunc);
}

void URightClickDragClutchMechanic::Setup(IBehaviorRegistrar* Register, TFunction<bool(const FInputDeviceState&)>  ClutchModifierFunc)
{
	UClickDragInputBehavior* ClickDragBehavior = NewObject<UClickDragInputBehavior>(this);
	ClickDragBehavior->SetUseRightMouseButton();
	ClickDragBehavior->Modifiers.RegisterModifier(local::RightClickDragClutchMechanic_CaptureModifier, ClutchModifierFunc);
	ClickDragBehavior->Initialize(this);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>(this);
	HoverBehavior->Modifiers.RegisterModifier(local::RightClickDragClutchMechanic_CaptureModifier, ClutchModifierFunc);
	HoverBehavior->Initialize(this);

	Register->RegisterInputBehavior(ClickDragBehavior, this);
	Register->RegisterInputBehavior(HoverBehavior, this);
}

FInputRayHit URightClickDragClutchMechanic::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	return (bCaptureModifierDown && EnableClutchFilterFunc()) ? FInputRayHit(0.0) : FInputRayHit();
}

void URightClickDragClutchMechanic::OnClickPress(const FInputDeviceRay& PressPos)
{
	MouseDownPos = PressPos;
	LastMousePos = PressPos;
	if (OnChangeClutchState)
		OnChangeClutchState(false);
}

void URightClickDragClutchMechanic::OnClickDrag(const FInputDeviceRay& DragPos)
{
	FVector2D delta = DragPos.ScreenPosition - LastMousePos.ScreenPosition;
	LastMousePos = DragPos;
	if (OnClutchDelta2D)
		OnClutchDelta2D(delta.X, delta.Y);
	if (OnClutchDelta) {
		float deltaAmount = delta.X + -delta.Y;
		OnClutchDelta(deltaAmount);
	}
}

void URightClickDragClutchMechanic::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
	if (OnChangeClutchState)
		OnChangeClutchState(true);
}

void URightClickDragClutchMechanic::OnTerminateDragSequence()
{
	if (OnChangeClutchState)
		OnChangeClutchState(true);
}

void URightClickDragClutchMechanic::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::RightClickDragClutchMechanic_CaptureModifier)
	{
		bCaptureModifierDown = bIsOn;
	}
}
