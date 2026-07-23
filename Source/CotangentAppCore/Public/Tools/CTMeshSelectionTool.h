#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"

#include "MeshScene/DynamicMeshSO.h"

#include "Sculpting/MeshSculptToolBase.h"
#include "Mechanics/PolyLassoMarqueeMechanic.h"

#include "CTMeshSelectionTool.generated.h"

class UBrushStampIndicator;
class UPreviewMesh;
class URightClickDragClutchMechanic;
namespace GS { struct FBrushROICache; }
namespace GS { struct FMeshDijkstraCache; }

UENUM()
enum class ECTMeshSelectionBrushMode
{
	Sphere = 0,
	Unwrap = 1,
	Lasso = 2,

	LAST_SELECTION_MODE = 3
};

UCLASS()
class COTANGENTAPPCORE_API UCTMeshSelectionToolProperties : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:

	UPROPERTY(EditAnywhere, Category = Brush)
	FBrushToolRadius BrushSize;

	UPROPERTY(EditAnywhere, Category = Brush)
	ECTMeshSelectionBrushMode BrushType = ECTMeshSelectionBrushMode::Unwrap;

	UPROPERTY(EditAnywhere, Category = Brush)
	bool bBrushLoose = false;

	UPROPERTY(EditAnywhere, Category = Brush)
	bool bFrontFacing = true;

	UPROPERTY(EditAnywhere, Category = Brush)
	int AngleThreshold = 0;

};



UCLASS()
class COTANGENTAPPCORE_API UCTMeshSelectionToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
	virtual void PostBuildTool(UInteractiveTool* Tool, const FToolBuilderState& SceneState) const override;
};


UCLASS()
class COTANGENTAPPCORE_API UCTMeshSelectionTool : public UInteractiveTool,
	public IHoverBehaviorTarget, public IClickBehaviorTarget, public IClickDragBehaviorTarget,
	public IBehaviorRegistrar
{
	GENERATED_BODY()
protected:
	using FFrame3d = UE::Geometry::FFrame3d;
public:
	TObjectPtr<UDynamicMeshSO> TargetMesh;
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

	virtual bool HasSelection() const;

	virtual void ClearSelection();
	virtual void SelectAll();
	virtual void InvertSelection();
	virtual void ExpandToConnected();
	virtual void ExpandToGroups();
	virtual void InvertConnected();
	virtual void GrowSelection();
	virtual void ShrinkSelection();
	virtual void SelectLargest(bool bByArea);
	virtual void OptimizeSelection();

	virtual void DeleteSelectedTriangles();
	virtual void DisconnectSelectedTriangles();
	virtual void SeparateSelectedTriangles();
	virtual void NewPolygroupsForSelection();
	virtual void ClearPolygroupsForSelection();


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
	UPROPERTY()
	TObjectPtr<UCTMeshSelectionToolProperties> Settings;


	float GetBrushRadiusWorld() const;
	bool IsZeroBrushRadius() const;

	UPROPERTY()
	TObjectPtr<URightClickDragClutchMechanic> ResizeClutchMechanic;
	UPROPERTY()
	TObjectPtr<URightClickDragClutchMechanic> ExpandClutchMechanic;


	//
	// Brush support
	//
protected:
	UPROPERTY()
	TObjectPtr<UBrushStampIndicator> BrushIndicator;
	UPROPERTY()
	TObjectPtr<UPreviewMesh> BrushIndicatorMesh;
	UE::Geometry::FFrame3d IndicatorWorldFrame;

	FInputRayHit CalculateHit(FRay3d WorldRay);

	void OnBrushTypeChanged();

	UE::Geometry::FFrame3d CameraFrameWorld;
	UE::Geometry::FFrame3d CameraFrameLocal;

	TSharedPtr<GS::FBrushROICache> BrushROI;
	TArray<FVector> VertexNormals;
	void CalculateBrushRegion_Sphere(FRay3d WorldRay, FVector3d WorldHitPoint, int HitTri, TSet<int>& BrushedTris);
	void CalculateBrushRegion_Unwrap(FRay3d WorldRay, FVector3d WorldHitPoint, int HitTri, TSet<int>& BrushedTris);

	void ApplyROIFilters(TSet<int>& TriangleROI, bool bConnected, int SeedTriID = -1);

	FInputDeviceRay LastClickStartPos;
	bool bLastWasSingleClick = false;
	FDateTime LastClickStartTime;

	// Growing support
	TSet<int> InitialGrowShrinkSelection, CurGrowShrinkSelection;
	TSharedPtr<GS::FMeshDijkstraCache> GeodesicCache;
	double CurGrowShrinkParam;
	void InitializeGeodesicCache();
	void ResetGeodesicCache();
	void BeginGeodesicGrowShrink();
	void UpdateGeodesicGrowShrink();
	void EndGeodesicGrowShrink();

	//
	// Marquee Support
	//
public:
	UPROPERTY()
	TObjectPtr<UPolyLassoMarqueeMechanic> PolyLassoMechanic;

protected:
	TArray<int> TempLassoBuffer;
	void OnPolyLassoFinished(const FCameraPolyLasso& Lasso, bool bCanceled);

};