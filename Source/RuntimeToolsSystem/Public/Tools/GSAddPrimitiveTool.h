#pragma once

#include "AddPrimitiveTool.h"
#include "GSAddPrimitiveTool.generated.h"


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAddBoxPrimitiveTool : public UAddPrimitiveTool
{
	GENERATED_BODY()
public:
	explicit UGSAddBoxPrimitiveTool(const FObjectInitializer& ObjectInitializer);

	virtual void Setup() override;
	virtual void ResetToDefaults();

	UProceduralBoxToolProperties* GetBoxProperties() const { return Cast<UProceduralBoxToolProperties>(ShapeSettings); }
	virtual void GenerateMesh(FDynamicMesh3* OutMesh) const override;


	// UAddPrimitiveTool relies on PostEditChangeProperty to be notified of property set changes (wtf??)
	virtual void NotifyToolSettingsModified();
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAddBoxPrimitiveToolBuilder : public UAddPrimitiveToolBuilder
{
	GENERATED_BODY()
public:
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};




