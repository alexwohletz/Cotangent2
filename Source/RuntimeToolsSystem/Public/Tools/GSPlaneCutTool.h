#pragma once

#include "PlaneCutTool.h"
#include "GSPlaneCutTool.generated.h"


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSPlaneCutTool : public UPlaneCutTool
{
	GENERATED_BODY()
public:
	virtual void Setup() override;
	virtual void ResetToDefaults();

	UPlaneCutToolProperties* GetPlaneCutProperties() const { return BasicProperties; }

	void ApplyCut() { this->Cut(); }
	void ApplyFlipPlane() { this->FlipPlane(); }
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSPlaneCutToolBuilder : public UPlaneCutToolBuilder
{
	GENERATED_BODY()
public:
	virtual UMultiSelectionMeshEditingTool* CreateNewTool(const FToolBuilderState& SceneState) const override;
};



