#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "Templates/PimplPtr.h"

#include "CTAutoUVTool.generated.h"

class UWorld;
class UDynamicMeshSO;
class UMeshOpPreviewWithBackgroundCompute;
class UMaterialInstanceDynamic;
class UGSAppMeshElementsVisualizerExt;
class FCTAutoUVOpFactory;
namespace UE::Geometry { class FDynamicMeshOperator; }


UENUM()
enum class ECTAutoUVVisualizationMode : uint8
{
	Shaded,
	UVs
};


UCLASS()
class COTANGENTAPPCORE_API UCTAutoUVToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Only regenerate UVs on triangles that currently have no UV assignment, leaving existing UVs untouched */
	UPROPERTY(EditAnywhere, Category = "Mode")
	bool bRegenerateUnsetOnly = true;

	/** Approximate number of initial mesh patches to seed UV island generation */
	UPROPERTY(EditAnywhere, Category = "Island Generation", meta = (ClampMin = "1", ClampMax = "10000"))
	int TargetPatchCount = 100;

	/** Weight given to surface normal alignment when growing initial patches; larger values prefer flatter patches */
	UPROPERTY(EditAnywhere, Category = "Island Generation", meta = (ClampMin = "0.0", ClampMax = "10.0"))
	float PatchNormalWeight = 1.0f;

	/** Number of smoothing steps; slightly increases distortion but produces more stable results */
	UPROPERTY(EditAnywhere, Category = "Island Generation", meta = (ClampMin = "0", ClampMax = "1000"))
	int SmoothingSteps = 5;

	/** Smoothing parameter; larger values result in faster smoothing in each step */
	UPROPERTY(EditAnywhere, Category = "Island Generation", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SmoothingAlpha = 0.25f;

	/** Threshold for stretching and distortion below which island merging is allowed; larger values increase the allowable UV distortion */
	UPROPERTY(EditAnywhere, Category = "Merging", meta = (ClampMin = "1.0", ClampMax = "5.0"))
	float MergingDistortionThreshold = 1.2f;

	/** Threshold for the average face normal deviation below which island merging is allowed */
	UPROPERTY(EditAnywhere, Category = "Merging", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float MergingAngleThreshold = 45.0f;
};


UCLASS()
class COTANGENTAPPCORE_API UCTAutoUVTool_VisualizationOptions : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = "Visualization")
	ECTAutoUVVisualizationMode VisualizationMode = ECTAutoUVVisualizationMode::UVs;

	UPROPERTY(EditAnywhere, Category = "Visualization")
	bool bShowBorders = true;

	UPROPERTY(EditAnywhere, Category = "Visualization")
	bool bShowUVSeams = true;

	UPROPERTY(EditAnywhere, Category = "Visualization")
	bool bShowNormalSeams = false;

	UPROPERTY(EditAnywhere, Category = "Visualization", meta=(ClampMin="1.0", ClampMax="500.0"))
	float CheckerDensity = 100.0f;
};


UCLASS()
class COTANGENTAPPCORE_API UCTAutoUVToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
	virtual void PostSetupTool(UInteractiveTool* Tool, const FToolBuilderState& SceneState) const override;
};


UCLASS()
class COTANGENTAPPCORE_API UCTAutoUVTool : public UInteractiveTool
{
	GENERATED_BODY()
public:
	UCTAutoUVTool();

	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void OnTick(float DeltaTime) override;

	virtual bool HasCancel() const override { return true; }
	virtual bool HasAccept() const override { return true; }
	virtual bool CanAccept() const override;

	virtual void ResetToDefaults();

public:
	UPROPERTY()
	TObjectPtr<UWorld> TargetWorld;

	UPROPERTY()
	TObjectPtr<UDynamicMeshSO> TargetMeshSO;

	UPROPERTY()
	TObjectPtr<UCTAutoUVToolSettings> Settings;

	UPROPERTY()
	TObjectPtr<UCTAutoUVTool_VisualizationOptions> VisualizationOptions;

	UPROPERTY()
	TObjectPtr<UMeshOpPreviewWithBackgroundCompute> EditCompute = nullptr;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> CheckerMaterial = nullptr;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> OriginalMaterials;

	UPROPERTY()
	TObjectPtr<UGSAppMeshElementsVisualizerExt> MeshElementsDisplay;

	/** True if the input mesh has at least one triangle with no UV assignment; controls visibility of the "unset-only" checkbox */
	bool bHasUnsetUVs = false;

protected:
	void HandleOpCompleted(const UE::Geometry::FDynamicMeshOperator* Op);

	ECTAutoUVVisualizationMode CurVisualizationMode = ECTAutoUVVisualizationMode::Shaded;
	void UpdateVisualizationMode();
	void UpdateCheckerDensity();

	TPimplPtr<FCTAutoUVOpFactory> OperatorFactory;
	friend class FCTAutoUVOpFactory;
};
