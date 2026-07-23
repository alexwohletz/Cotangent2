#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"

#include "FrameTypes.h"

#include "CTSplitMeshesTool.generated.h"

class UWorld;
class UDynamicMeshSO;
class UPreviewMesh;
class UMeshWireframeComponent;

UENUM()
enum class ECTSplitMeshesMode
{
	ByComponent = 0,
	ByGroup = 1
};

UENUM()
enum class ECTSplitMeshesNewPivots
{
	FromSource = 0,
	Center = 1,
	Base = 2
};

UCLASS()
class COTANGENTAPPCORE_API UCTSplitMeshesToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = Settings)
	ECTSplitMeshesMode SplitMode = ECTSplitMeshesMode::ByComponent;

	UPROPERTY(EditAnywhere, Category = Settings)
	ECTSplitMeshesNewPivots PivotMode = ECTSplitMeshesNewPivots::FromSource;

	UPROPERTY(EditAnywhere, Category = Settings)
	bool bDeleteExisting = true;

	// show number of new meshes
};

UCLASS()
class COTANGENTAPPCORE_API UCTSplitMeshesToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};

UCLASS()
class COTANGENTAPPCORE_API UCTSplitMeshesTool : public UInteractiveTool,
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
	TObjectPtr<UCTSplitMeshesToolSettings> Settings;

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