#pragma once

#include "DynamicMeshSculptTool.h"
#include "GSDynamicMeshSculptTool.generated.h"

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSDynamicMeshSculptToolBuilder : public UDynamicMeshSculptToolBuilder
{
	GENERATED_BODY()
public:
	virtual UMeshSurfacePointTool* CreateNewTool(const FToolBuilderState& SceneState) const override;
};


UCLASS(BlueprintType)
class RUNTIMETOOLSSYSTEM_API UGSDynamicMeshSculptToolExtendedSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY()
	bool bEnableRemeshInSmoothing = true;

	UPROPERTY()
	int RemeshTargetSize = 0;
};




UCLASS(BlueprintType)
class RUNTIMETOOLSSYSTEM_API UGSDynamicMeshSculptTool : public UDynamicMeshSculptTool
{
	GENERATED_BODY()

public:
	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void ResetToDefaults();

	TObjectPtr<UGSDynamicMeshSculptToolExtendedSettings> ExtendedSettings;
};