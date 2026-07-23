#pragma once

#include "BaseTools/BaseCreateFromSelectedTool.h"
#include "CSGMeshesTool.h"
#include "GSMeshBooleanTool.generated.h"


UENUM(BlueprintType)
enum class EGSMeshBooleanOpType : uint8
{
	DifferenceAB = 0,
	DifferenceBA = 1,
	Intersect = 2,
	Union = 3
};


UCLASS(BlueprintType)
class RUNTIMETOOLSSYSTEM_API UGSMeshBooleanToolProperties : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite)
	EGSMeshBooleanOpType OperationType;
};


UCLASS(BlueprintType)
class RUNTIMETOOLSSYSTEM_API UGSMeshBooleanTool : public UCSGMeshesTool
{
	GENERATED_BODY()

public:
	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void ResetToDefaults();

	UPROPERTY(BlueprintReadOnly)
	UGSMeshBooleanToolProperties* RuntimeProperties;

	UCSGMeshesToolProperties* GetCSGProperties() const { return this->CSGProperties; }
};



UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSMeshBooleanToolBuilder : public UCSGMeshesToolBuilder
{
	GENERATED_BODY()
public:
	virtual UMultiSelectionMeshEditingTool* CreateNewTool(const FToolBuilderState& SceneState) const override;
};
