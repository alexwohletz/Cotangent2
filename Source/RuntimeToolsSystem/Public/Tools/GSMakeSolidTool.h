#pragma once

#include "VoxelSolidifyMeshesTool.h"
#include "GSMakeSolidTool.generated.h"


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSMakeSolidTool : public UVoxelSolidifyMeshesTool
{
	GENERATED_BODY()
public:
	virtual void SetupProperties() override;
	virtual void ResetToDefaults();

	virtual void SetPreviewCallbacks() override;

	UVoxelProperties* GetVoxelProperties() const { return VoxProperties; }
	UVoxelSolidifyMeshesToolProperties* GetSolidifyProperties() const { return SolidifyProperties; }

protected:
	virtual void ConvertInputsAndSetPreviewMaterials(bool bSetPreviewMesh) override;
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSMakeSolidToolBuilder : public UVoxelSolidifyMeshesToolBuilder
{
	GENERATED_BODY()
public:
	virtual UMultiSelectionMeshEditingTool* CreateNewTool(const FToolBuilderState& SceneState) const override;
};



