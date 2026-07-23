#include "Interaction/SceneObjectSelectionInteraction.h"
#include "MeshScene/GSSceneSubsystem.h"


void USceneObjectSelectionInteraction::Initialize(TUniqueFunction<bool()> CanChangeSelectionCallbackIn)
{
	CanChangeSelectionCallback = MoveTemp(CanChangeSelectionCallbackIn);

	// create click behavior and set ourselves as click target
	ClickBehavior = NewObject<USingleClickInputBehavior>();
	ClickBehavior->Modifiers.RegisterModifier(AddToSelectionModifier, FInputDeviceState::IsShiftKeyDown);
	ClickBehavior->Modifiers.RegisterModifier(ToggleSelectionModifier, FInputDeviceState::IsCtrlKeyDown);
	ClickBehavior->Initialize(this);

	BehaviorSet = NewObject<UInputBehaviorSet>();
	BehaviorSet->Add(ClickBehavior, this);
}


void USceneObjectSelectionInteraction::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	// update modifier state flags
	if (ModifierID == AddToSelectionModifier)
	{
		bAddToSelectionEnabled = bIsOn;
	}
	else if (ModifierID == ToggleSelectionModifier)
	{
		bToggleSelectionEnabled = bIsOn;
	}
}


FInputRayHit USceneObjectSelectionInteraction::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	FInputRayHit RayHit;

	if (CanChangeSelectionCallback() == false)
	{
		return RayHit;
	}

	FGSHitResult HitResult;
	UGSSceneObject* HitObject = UGSSceneSubsystem::Get()->FindNearestHitObject(ClickPos.WorldRay, HitResult);

	if (HitObject != nullptr)
	{
		RayHit.bHit = true;
		RayHit.HitDepth = HitResult.HitDistance;
		RayHit.HitNormal = HitResult.HitNormal;
		RayHit.bHasHitNormal = true;
		RayHit.HitIdentifier = HitResult.HitElementID;
		RayHit.HitOwner = HitObject;
	}
	else 
	{
		RayHit.bHit = true;
		RayHit.HitDepth = TNumericLimits<float>::Max();
		RayHit.HitIdentifier = 0;
		RayHit.HitOwner = this;
	}
	return RayHit;
}

void USceneObjectSelectionInteraction::OnClicked(const FInputDeviceRay& ClickPos)
{
	FGSHitResult HitResult;
	UGSSceneObject* HitObject = UGSSceneSubsystem::Get()->FindNearestHitObject(ClickPos.WorldRay, HitResult);

	if (HitObject != nullptr)
	{
		if (bAddToSelectionEnabled)
		{
			UGSSceneSubsystem::Get()->SetSelected(HitObject, false, false);
		}
		else if (bToggleSelectionEnabled)
		{
			UGSSceneSubsystem::Get()->ToggleSelected(HitObject);
		}
		else
		{
			UGSSceneSubsystem::Get()->SetSelected(HitObject, false, true);
		}
	}
	else
	{
		UGSSceneSubsystem::Get()->ClearSelection();
	}

}
