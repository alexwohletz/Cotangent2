#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "InteractiveToolQueryInterfaces.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"
#include "MeshScene/GSSceneObject.h"		// only for FGSHitResult
#include "DynamicMesh/DynamicMesh3.h"
#include "Polygon2.h"

#include "FrameTypes.h"

#include "CTMeshLabelTool.generated.h"

class UWorld;
class AActor;
class UDynamicMeshSO;
class UPreviewMesh;
class URightClickDragClutchMechanic;

class UText3DComponent;

UENUM()
enum class ECTMeshLabelOffsetMode : uint8
{
	Wrapped = 0,
	Fixed = 1
};


UCLASS()
class COTANGENTAPPCORE_API UCTMeshLabelToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = Settings)
	FString Text = TEXT("Label");

	UPROPERTY(EditAnywhere, Category = Settings)
	float CharHeight = 10.0f;

	UPROPERTY(EditAnywhere, Category = Settings)
	float Rotation = 0.0f;

	UPROPERTY(EditAnywhere, Category = Settings)
	float Height = 1.0f;

	UPROPERTY(EditAnywhere, Category = Settings)
	ECTMeshLabelOffsetMode OffsetMode = ECTMeshLabelOffsetMode::Fixed;
};

UCLASS()
class COTANGENTAPPCORE_API UCTMeshLabelToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};

UCLASS()
class COTANGENTAPPCORE_API UCTMeshLabelTool : public UInteractiveTool,
	public IHoverBehaviorTarget, public IClickBehaviorTarget, public IClickDragBehaviorTarget,
	public IBehaviorRegistrar,
	public IInteractiveToolCameraFocusAPI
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
	virtual bool CanAccept() const override;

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

	// IInteractiveToolCameraFocusAPI implementation
	virtual bool SupportsWorldSpaceFocusBox() override { return true; }
	virtual FBox GetWorldSpaceFocusBox() override;
	//virtual bool SupportsWorldSpaceFocusPoint() override { return false; }
	//virtual bool GetWorldSpaceFocusPoint(const FRay& WorldRay, FVector& PointOut) override { return false; }


	UPROPERTY()
	TObjectPtr<URightClickDragClutchMechanic> ResizeClutchMechanic;

public:
	UPROPERTY()
	TObjectPtr<UWorld> TargetWorld;

	UPROPERTY()
	TObjectPtr<UCTMeshLabelToolSettings> Settings;


	UPROPERTY()
	TObjectPtr<UDynamicMeshSO> TargetMeshSO;

	UPROPERTY()
	TObjectPtr<UPreviewMesh> TargetPreviewMesh;

	UPROPERTY()
	TObjectPtr<UPreviewMesh> TextPreviewMesh;


	UPROPERTY()
	TObjectPtr<AActor> TextComponentActor;
	UPROPERTY()
	TObjectPtr<UText3DComponent> TextComponent;

protected:

	TSet<int> TextROI;	// roi on base mesh - these triangles will be hidden
	bool IsTriInTextROI(int TriangleID) const;

	TSet<int> TextTris;	// letter triangles on TextPreviewMesh
	bool IsTriInLetter(int TriangleID) const;

	FGSHitResult LastHitResult;
	UE::Geometry::FFrame3d WorldFrame;

	// UText3DComponent management - it updates letters async, so we
	// need to wait for a delegate to fire
	int CurrentNumLines = 1;
	void OnTextRebuildRequired();
	void UpdateTextComponent();
	void UpdateTextComponentSetting();	// settings that do not require a rebuild
	void OnTextUpdateComplete();

	bool bTextComponentUpdatePending = false;
	bool bWaitingForTextComponentUpdate = false;

	// 2D letter polygons - we get these by copying static meshes out of
	// UText3DComponent and doing a planecut (horrible...)
	TArray<UE::Geometry::FPolygon2d> LettersPolygons;
	UE::Geometry::FAxisAlignedBox2d LettersBounds2D;
	void UpdateLettersInfo();
	bool bLettersInfoValid = false;

	// (expmap) UV parameterization of part of the base mesh
	void UpdateROI();
	UE::Geometry::FDynamicMesh3 LastTextROIMesh;
	bool bROIUpdatePending = false;

	// insert the LettersPolygons into LastTextROIMesh in expmap UV-space,
	// then find the interior triangles and extrude them
	void UpdateFinalResult();
	bool bFinalResultPending = false;
};