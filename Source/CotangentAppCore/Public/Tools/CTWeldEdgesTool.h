#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"

#include "FrameTypes.h"

#include "CTWeldEdgesTool.generated.h"

class UWorld;
class UDynamicMeshSO;
class UPreviewMesh;
class UMeshWireframeComponent;

UCLASS()
class COTANGENTAPPCORE_API UCTWeldEdgesToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = Settings)
	bool bResolveTJunctions = true;

	UPROPERTY(EditAnywhere, Category = Settings)
	bool bOnlyUnique = false;

	UPROPERTY(EditAnywhere, Category = Settings)
	int ToleranceScale = 1;

	// show initial & remaining open boundary edges as a text label
};

UCLASS()
class COTANGENTAPPCORE_API UCTWeldEdgesToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};

UCLASS()
class COTANGENTAPPCORE_API UCTWeldEdgesTool : public UInteractiveTool,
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


public:
	UPROPERTY()
	TObjectPtr<UWorld> TargetWorld;

	UPROPERTY()
	TObjectPtr<UCTWeldEdgesToolSettings> Settings;

protected:
	UPROPERTY()
	TArray<TObjectPtr<UDynamicMeshSO>> TargetMeshes;

	UPROPERTY()
	TArray<TObjectPtr<UPreviewMesh>> TargetPreviews;

	UPROPERTY()
	TArray<TObjectPtr<UMeshWireframeComponent>> TargetBoundaries;

	TArray<bool> ModifiedFlags;

	void InitializePreviews();
	void UpdatePreview(UDynamicMeshSO* MeshSO, UPreviewMesh* PreviewMesh, UMeshWireframeComponent* PreviewWires, bool& bModifiedOut);
	void UpdateAllPreviews(bool bParallel);
	bool bPreviewsValid = false;
};