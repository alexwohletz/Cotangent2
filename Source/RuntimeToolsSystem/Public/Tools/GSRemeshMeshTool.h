#pragma once

#include "RemeshMeshTool.h"
#include "ModelingOperators.h"
#include "GSRemeshMeshTool.generated.h"

/** ToolBuilder for URuntimeDrawPolygonTool instances */
UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSRemeshMeshToolBuilder : public URemeshMeshToolBuilder
{
	GENERATED_BODY()
public:
	virtual UMultiSelectionMeshEditingTool* CreateNewTool(const FToolBuilderState& SceneState) const override;
};



enum class ERemeshTargetType
{
	TriangleCount = 0,
	TrianglePercent = 1,
	EdgeLengthPercent = 2
};


UCLASS(BlueprintType)
class RUNTIMETOOLSSYSTEM_API UGSRemeshMeshTool : public URemeshMeshTool
{
	GENERATED_BODY()

public:
	virtual void Setup() override;
	virtual void ResetToDefaults();

	virtual TUniquePtr<UE::Geometry::FDynamicMeshOperator> MakeNewOperator() override;

	int GetInitialTriCount() const;

	void SetTargetType(ERemeshTargetType NewType);
	ERemeshTargetType GetTargetType() const { return TargetType; }

	void SetTargetCount(int Count);
	int GetTargetCount() const { return TargetCount; }

	void SetTargetPercent(int Percent);
	int GetTargetPercent() const { return TargetPercent; }

	void SetTargetEdgeLengthPercent(int Percent);
	int GetTargetEdgeLengthPercent() const { return TargetEdgeLengthPercent; }

protected:
	ERemeshTargetType TargetType = ERemeshTargetType::TrianglePercent;
	int TargetCount = 0;
	int TargetPercent = 100;
	int TargetEdgeLengthPercent = 100;
	int InitialTriCount = 0;
	double InitialTargetEdgeLength = 0;
	void UpdateParameters();
};