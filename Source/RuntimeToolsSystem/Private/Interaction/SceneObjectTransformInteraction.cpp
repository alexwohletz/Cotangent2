#include "Interaction/SceneObjectTransformInteraction.h"

#include "MeshScene/GSSceneSubsystem.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"

#include "BaseGizmos/CombinedTransformGizmo.h"
#include "BaseGizmos/TransformProxy.h"
#include "BaseGizmos/TransformGizmoUtil.h"

void USceneObjectTransformInteraction::Initialize(TUniqueFunction<bool()> GizmoEnabledCallbackIn)
{
	GizmoEnabledCallback = MoveTemp(GizmoEnabledCallbackIn);

	SelectionChangedEventHandle = UGSSceneSubsystem::Get()->OnSelectionModified.AddLambda([this](UGSSceneSubsystem* SceneSubsystem)
	{
		UpdateGizmoTargets(SceneSubsystem->GetSelection());
	});

}

void USceneObjectTransformInteraction::Shutdown()
{
	if (SelectionChangedEventHandle.IsValid())
	{
		if (UGSSceneSubsystem::Get())
		{
			UGSSceneSubsystem::Get()->OnSelectionModified.Remove(SelectionChangedEventHandle);
		}
		SelectionChangedEventHandle = FDelegateHandle();
	}

	TArray<UGSSceneObject*> EmptySelection;
	UpdateGizmoTargets(EmptySelection);
}


void USceneObjectTransformInteraction::SetEnableScaling(bool bEnable)
{
	if (bEnable != bEnableScaling)
	{
		bEnableScaling = bEnable;
		ForceUpdateGizmoState();
	}
}

void USceneObjectTransformInteraction::SetEnableNonUniformScaling(bool bEnable)
{
	if (bEnable != bEnableNonUniformScaling)
	{
		bEnableNonUniformScaling = bEnable;
		ForceUpdateGizmoState();
	}
}

void USceneObjectTransformInteraction::SetSelectedGizmoEnabled(bool bEnabled)
{
	if (bEnableSceneGizmo != bEnabled)
	{
		bEnableSceneGizmo = bEnabled;
		ForceUpdateGizmoState();
	}
}

void USceneObjectTransformInteraction::ForceUpdateGizmoState()
{
	if (UGSSceneSubsystem::Get())
	{
		UpdateGizmoTargets(UGSSceneSubsystem::Get()->GetSelection());
	}
}


void USceneObjectTransformInteraction::UpdateGizmoTargets(const TArray<UGSSceneObject*>& Selection)
{
	UInteractiveGizmoManager* GizmoManager = URuntimeToolsFrameworkSubsystem::Get()->ToolsContext->GizmoManager;

	// destroy existing gizmos if we have any
	if (TransformGizmo != nullptr)
	{
		GizmoManager->DestroyAllGizmosByOwner(this);
		TransformGizmo = nullptr;
		TransformProxy = nullptr;
	}

	// if no selection, no gizmo
	if (bEnableSceneGizmo == false || Selection.Num() == 0 || GizmoEnabledCallback() == false )
		return;

	// Note we actually *have* to create a new UTransformProxy here currently...
	// because these UTransformProxy instances are kept alive by the Undo/Redo history (!!).
	// There is not actually any FChange being emitted for the UGSSceneObject/Actor transform changes,
	// it all is happening via the UTransformProxy holding onto UGSSceneObject* refs
	// (which seems like it might break catastrophically....)
	TransformProxy = NewObject<UTransformProxy>(this);
	for (UGSSceneObject* SO : Selection)
	{
		// would be nice if this worked on Actors...
		TransformProxy->AddComponent(SO->GetActor()->GetRootComponent());
	}

	ETransformGizmoSubElements GizmoElements = ETransformGizmoSubElements::FullTranslateRotateScale;
	if (bEnableScaling == false)
	{
		GizmoElements = ETransformGizmoSubElements::StandardTranslateRotate;
	}
	else if (bEnableNonUniformScaling == false || Selection.Num() > 1)		// cannot nonuniform-scale multiple objects
	{
		GizmoElements = ETransformGizmoSubElements::TranslateRotateUniformScale;
	}

	TransformGizmo = UE::TransformGizmoUtil::CreateCustomTransformGizmo(GizmoManager, GizmoElements, this);
	TransformGizmo->SetActiveTarget(TransformProxy);

	// optionally ignore coordinate system setting
	//TransformGizmo->bUseContextCoordinateSystem = false;
	//TransformGizmo->CurrentCoordinateSystem = EToolContextCoordinateSystem::Local;
}