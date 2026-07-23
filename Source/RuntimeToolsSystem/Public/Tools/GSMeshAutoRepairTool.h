// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "BaseTools/SingleSelectionMeshEditingTool.h"
#include "InteractiveToolBuilder.h"
//#include "MeshOpPreviewHelpers.h"

#include "GSMeshAutoRepairTool.generated.h"

class UPreviewMesh;
namespace UE::Geometry { class FDynamicMesh3; }

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSMeshAutoRepairToolBuilder : public USingleSelectionMeshEditingToolBuilder
{
	GENERATED_BODY()
public:
	virtual USingleSelectionMeshEditingTool* CreateNewTool(const FToolBuilderState& SceneState) const override;
};


UENUM()
enum class EMeshAutoRepairRemoveMode
{
	None = 0,
	Interior = 1,
	Occluded = 2
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSMeshAutoRepairToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY()
	double RepairTolerance = 1e-06;

	UPROPERTY()
	double MinEdgeLength = 0.0001;

	UPROPERTY()
	int ErosionIterations = 5;

	UPROPERTY()
	EMeshAutoRepairRemoveMode RemoveMode = EMeshAutoRepairRemoveMode::None;

	UPROPERTY()
	bool bApplySelfUnion = true;
};

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSMeshAutoRepairTool : public USingleSelectionMeshEditingTool
{
	GENERATED_BODY()

public:

	virtual void Setup() override;
	virtual void OnShutdown(EToolShutdownType ShutdownType) override;
	void OnTick(float DeltaTime);
	virtual void ResetToDefaults();

	virtual bool HasCancel() const override { return true; }
	virtual bool HasAccept() const override { return true; }
	virtual bool CanAccept() const override;


public:
	UPROPERTY()
	TObjectPtr<UGSMeshAutoRepairToolSettings> Settings;

protected:

	UPROPERTY()
	TObjectPtr<UPreviewMesh> PreviewMesh = nullptr;

	TSharedPtr<UE::Geometry::FDynamicMesh3> OriginalMesh;

	bool bResultValid = false;
	void UpdateResult();

};
