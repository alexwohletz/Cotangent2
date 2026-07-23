// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "HoleFillTool.h"
#include "InteractiveToolBuilder.h"

#include "CTHoleFillTool.generated.h"


UCLASS()
class COTANGENTAPPCORE_API UCTHoleFillToolBuilder : public UHoleFillToolBuilder
{
	GENERATED_BODY()
public:
	virtual USingleSelectionMeshEditingTool* CreateNewTool(const FToolBuilderState& SceneState) const override;
};


UCLASS()
class COTANGENTAPPCORE_API UCTHoleFillTool : public UHoleFillTool
{
	GENERATED_BODY()
public:
	virtual void Setup() override;
	virtual void OnTick(float DeltaTime) override;
	virtual void OnShutdown(EToolShutdownType ShutdownType) override;
	virtual void ResetToDefaults();

	UHoleFillToolProperties* GetProperties() const { return Properties; }
	USmoothHoleFillProperties* GetSmoothFillProperties() const { return SmoothHoleFillProperties; }
	UHoleFillStatisticsProperties* GetStatistics() const { return Statistics; }

protected:
	// Snapshot of TriangleIDs present in OriginalMesh at Setup. Any TriangleID
	// not in this set is treated as a fill triangle and has its UVs cleared
	// (in both the live preview and on the committed result mesh).
	TSet<int32> InitialTriangleIDs;

	// Set in OnOpCompleted; on the next tick (after Preview->Tick has swapped
	// the new result mesh in) we clear UVs on fill triangles in the preview mesh.
	bool bPendingClearFillUVs = false;

	void ClearFillTriangleUVs(UE::Geometry::FDynamicMesh3& Mesh);
};
