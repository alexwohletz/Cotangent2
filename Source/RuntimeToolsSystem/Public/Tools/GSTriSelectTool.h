#pragma once

#include "MeshSelectionTool.h"
#include "GSTriSelectTool.generated.h"


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSTriSelectTool : public UMeshSelectionTool
{
	GENERATED_BODY()
public:
	virtual void Setup() override;

	// base MeshSelectionTool doesn't property update wireframe...
	void DoSmoothBoundaryStep();
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSTriSelectToolBuilder : public UMeshSelectionToolBuilder
{
	GENERATED_BODY()
public:
	virtual UMeshSurfacePointTool* CreateNewTool(const FToolBuilderState& SceneState) const override;
};

