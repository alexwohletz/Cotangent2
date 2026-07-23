#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"

#include "FrameTypes.h"

#include "CTCompareMeshesTool.generated.h"

class UWorld;
class UDynamicMeshSO;
class UPreviewMesh;
class UMeshWireframeComponent;
class UMaterialInstanceDynamic;


UENUM()
enum class ECTCompareMeshToolPreset : uint8
{
	Custom = 0,
	Original = 1,
	Reference = 2,
	Added = 3,
	Removed = 4,
	Deltas = 5,

	LastPreset
};

UENUM()
enum class ECTCompareMeshToolDisplayMode : uint8
{
	Visible = 0,
	Hidden = 1,
	Transparent = 2
};


UCLASS()
class COTANGENTAPPCORE_API UCTCompareMeshesToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = "Compare")
	ECTCompareMeshToolPreset Preset = ECTCompareMeshToolPreset::Deltas;

	UPROPERTY(EditAnywhere, Category = "Compare")
	bool bShowRemoved = true;

	UPROPERTY(EditAnywhere, Category = "Compare")
	bool bShowAdded = true;

	UPROPERTY(EditAnywhere, Category = "Compare")
	ECTCompareMeshToolDisplayMode ShowA = ECTCompareMeshToolDisplayMode::Transparent;

	UPROPERTY(EditAnywhere, Category = "Compare")
	ECTCompareMeshToolDisplayMode ShowB = ECTCompareMeshToolDisplayMode::Hidden;
};

UCLASS()
class COTANGENTAPPCORE_API UCTCompareMeshesToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};

UCLASS()
class COTANGENTAPPCORE_API UCTCompareMeshesTool : public UInteractiveTool,
	public IHoverBehaviorTarget, public IClickBehaviorTarget, public IClickDragBehaviorTarget,
	public IBehaviorRegistrar
{
	GENERATED_BODY()
protected:
	using FFrame3d = UE::Geometry::FFrame3d;
public:
	bool bShiftToggle = false;
	bool bCtrlToggle = false;

public:
	virtual void Setup() override;
	virtual void OnTick(float DeltaTime);
	virtual void Render(IToolsContextRenderAPI* RenderAPI) override;
	virtual void DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI) override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void RegisterActions(FInteractiveToolActionSet& ActionSet) override;
	virtual void ResetToDefaults();

	virtual bool HasCancel() const override { return true; }
	virtual bool HasAccept() const override { return true; }
	virtual bool CanAccept() const override { return true; }

public:
	// IClickBehaviorTarget implementation
	virtual FInputRayHit IsHitByClick(const FInputDeviceRay& ClickPos) override;
	virtual void OnClicked(const FInputDeviceRay& ClickPos) override;

	// IClickDragBehaviorTarget implementation
	virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay& PressPos) override;
	virtual void OnClickPress(const FInputDeviceRay& PressPos) override;
	virtual void OnClickDrag(const FInputDeviceRay& DragPos) override;
	virtual void OnClickRelease(const FInputDeviceRay& ReleasePos) override;
	virtual void OnTerminateDragSequence() override;
	virtual void OnUpdateModifierState(int ModifierID, bool bIsOn) override;

	// IHoverBehaviorTarget implementation
	virtual FInputRayHit BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos) override;
	virtual void OnBeginHover(const FInputDeviceRay& DevicePos) override;
	virtual bool OnUpdateHover(const FInputDeviceRay& DevicePos) override;
	virtual void OnEndHover() override;

	// IBehaviorRegistrar implementation
	virtual void RegisterInputBehavior(UInputBehavior* Behavior, void* Source) { AddInputBehavior(Behavior, Source); }

public:
	void SetTargetMeshes(const TArray<UDynamicMeshSO*>& Meshes);

	UDynamicMeshSO* GetTarget() const { return CompareTarget; }
	UDynamicMeshSO* GetReference() const { return CompareReference; }

	void SetPreset(ECTCompareMeshToolPreset Preset);

public:
	UPROPERTY()
	TObjectPtr<UWorld> TargetWorld;

	UPROPERTY()
	TObjectPtr<UCTCompareMeshesToolSettings> Settings;

protected:
	UPROPERTY()
	TArray<TObjectPtr<UDynamicMeshSO>> TargetMeshes;

	UPROPERTY()
	TObjectPtr<UDynamicMeshSO> CompareTarget;

	FTransform TargetTransform;

	UPROPERTY()
	TObjectPtr<UDynamicMeshSO> CompareReference;

	UPROPERTY()
	TObjectPtr<UPreviewMesh> TargetCopy;
	UPROPERTY()
	TObjectPtr<UPreviewMesh> ReferenceCopy;


	UPROPERTY()
	TObjectPtr<UPreviewMesh> TargetPreview;

	UPROPERTY()
	TObjectPtr<UPreviewMesh> ReferencePreview;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> TransparentObjMaterial;


protected:

	void UpdateDisplay();


	void Compute_Differences_MeshBoolean(bool bAMinusB, bool bBMinusA);
};