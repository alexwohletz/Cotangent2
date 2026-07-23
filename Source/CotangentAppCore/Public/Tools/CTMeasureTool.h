#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"
#include "MeshScene/GSSceneObject.h"
#include "Util/UtilTypes.h"

#include "FrameTypes.h"

#include "CTMeasureTool.generated.h"

class UDynamicMeshSO;
class FToolDataVisualizer;
namespace UE::Geometry { class FDynamicMesh3; }

UENUM()
enum class ECTMeasureToolMode
{
	PointToPoint = 0,
	MinThickness = 1,
	EnclosingCircle = 2
};

UENUM()
enum class ECTMeasureToolSnapMode
{
	None = 0,
	Vertices = 1,
	Edges = 2,
	Centroids = 3
};

UENUM()
enum class ECTMeasureToolDirection
{
	AxisX = 0,
	AxisY = 1,
	AxisZ = 2,
	Normal = 3
};

UCLASS()
class COTANGENTAPPCORE_API UCTMeasureToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = Settings)
	ECTMeasureToolMode MeasureMode = ECTMeasureToolMode::MinThickness;

	UPROPERTY(EditAnywhere, Category = Settings)
	ECTMeasureToolSnapMode SnapMode = ECTMeasureToolSnapMode::None;

	UPROPERTY(EditAnywhere, Category = Settings)
	ECTMeasureToolDirection Direction = ECTMeasureToolDirection::Normal;

	UPROPERTY(EditAnywhere, Category = Settings)
	bool bWorldFrame = true;

	UPROPERTY(EditAnywhere, Category = Settings)
	int NumDecimals = 1;

	UPROPERTY(EditAnywhere, Category = Settings)
	bool bShowSaved = true;

	UPROPERTY(EditAnywhere, Category = Settings)
	FString SavedMeasureName;
};

UCLASS()
class COTANGENTAPPCORE_API UCTMeasureToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};

UCLASS()
class COTANGENTAPPCORE_API UCTMeasureTool : public UInteractiveTool,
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

	virtual FString GetCurrentMeasurementString() const;
	virtual FString GetCurrentMinMaxString(bool bWantMax) const;
	virtual FString GetCurrentAvgString() const;

	virtual void SaveCurrentMeasurement(FString Name);
	virtual void ClearMeasurements();
	inline virtual int NumSavedMeasurements() const { return SavedMeasurements.Num(); }
	virtual void EnumerateSavedMeasurements(
		TFunctionRef<void(ECTMeasureToolMode Type, FString Name, FVector3d Measurement)> Callback) const;

public:
	UPROPERTY()
	TObjectPtr<UCTMeasureToolSettings> Settings;


protected:
	UPROPERTY()
	TObjectPtr<UDynamicMeshSO> LastHitTargetSO;

	FInputDeviceRay LastUpdatePos;
	FGSHitResult LastHitResult;


	struct MeasureStats
	{
		FVector3d Min;
		FVector3d Max;
		FVector3d Accum;
		FIntVector3 Count;
	};

	struct MeasureInfo
	{
		ECTMeasureToolMode MeasureType;

		FString Name;
		int Number = 0;

		FVector3d WorldPosA, WorldPosB;
		FVector3d SurfaceHitPos;

		FVector3d Measurement;				// measurement parameters

		UE::Geometry::FFrame3d Frame;		// additional frame, may be local or world

		TArray<UE::Geometry::FSegment3d> Segments;	// additional segments

		MeasureStats Stats;
	};

	MeasureStats CurrentStats;
	MeasureInfo CurrentMeasurement;


	bool bHaveCurrentMeasurement = false;


	TArray<MeasureInfo> SavedMeasurements;

	GS::CalculationCache TempBuffers;

	FInputRayHit TryBegin_Measure(const FRay3d& WorldRay);
	void Update_Measure(const FRay3d& WorldRay);
	void Draw_Measure(FToolDataVisualizer& Render, const MeasureInfo& Info);

	FInputRayHit TryBegin_MinThickness(const FRay3d& WorldRay);
	void Update_MinThickness(const FRay3d& WorldRay);
	void Draw_MinThickness(FToolDataVisualizer& Render, const MeasureInfo& Info);

	FInputRayHit TryBegin_PointToPoint(const FRay3d& WorldRay);
	void Update_PointToPoint(const FRay3d& WorldRay);
	void Draw_PointToPoint(FToolDataVisualizer& Render, const MeasureInfo& Info);

	FInputRayHit TryBegin_MaxCircle(const FRay3d& WorldRay);
	void Update_MaxCircle(const FRay3d& WorldRay);
	void Draw_MaxCircle(FToolDataVisualizer& Render, const MeasureInfo& Info);

	void SnapHitPoint(const UE::Geometry::FDynamicMesh3& Mesh, FVector3d& LocalPos, int HitTriID) const;

};