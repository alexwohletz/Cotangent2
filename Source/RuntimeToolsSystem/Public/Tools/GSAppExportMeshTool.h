// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "InteractiveToolQueryInterfaces.h" // IInteractiveToolExclusiveToolAPI
#include "PropertyTypes/ActionButtonGroup.h"

// Re-use the enums and FGSFolderProperty from the UEToolbox ExportMeshTool
#include "Tools/ExportMeshTool.h"

#include "GSAppExportMeshTool.generated.h"

namespace GS { class DenseMesh; }
namespace GS { class PolyMesh; }
namespace GS { class GSErrorSet; }

class UDynamicMeshSO;
class UWorld;


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppExportMeshesToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};


// App-level file-format enum. Distinct from UEToolbox's EGSExportMeshesToolFormat
// so we can add formats here (e.g. GLB) without modifying the base header.
UENUM()
enum class EGSAppExportMeshesToolFormat : uint8
{
	OBJ,
	STL,
	GLB
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppExportMeshesToolProperties : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = "Settings", meta = (DisplayName = "Mesh File Format"))
	EGSAppExportMeshesToolFormat Format = EGSAppExportMeshesToolFormat::OBJ;

	/** Append all the input meshes into a single mesh and write a single file */
	UPROPERTY(EditAnywhere, Category = "Settings", meta = (EditCondition = "NumTargetObjects>1", EditConditionHides))
	bool bCombineInputs = false;

	/** Transform the meshes into World Space before exporting */
	UPROPERTY(EditAnywhere, Category = "Transform", meta = (EditCondition = "NumTargetObjects==1 || bCombineInputs == false"))
	bool bWorldSpace = false;

	/** Up-Axis Transform applied before exporting (Unreal is Z-up) */
	UPROPERTY(EditAnywhere, Category = "Transform", meta = (DisplayName = "Up Axis"))
	EExportMeshToolUpMode UpTransform = EExportMeshToolUpMode::Unmodified;

	/** Handedness Transform applied before exporting (Unreal is Left-Handed, most other 3D software is Right-Handed) */
	UPROPERTY(EditAnywhere, Category = "Transform", meta = (DisplayName = "Handedness"))
	EExportMeshHandedMode HandedTransform = EExportMeshHandedMode::LHStoRHS;

	/** Unreal units (centimeters) will be converted to these Units in the desination file */
	UPROPERTY(EditAnywhere, Category = "Transform")
	EExportMeshDestUnits Units = EExportMeshDestUnits::Centimeters;

	/** Scale applied to the exported mesh */
	UPROPERTY(EditAnywhere, Category = "Transform")
	double Scale = 1.0;

	UPROPERTY(EditAnywhere, Category = "Transform", meta=(TransientToolProperty))
	FGSActionButtonGroup TransformPresets;

	/** Derive each exported mesh filename from the Actor name */
	UPROPERTY(EditAnywhere, Category = "File Naming", meta = (EditCondition = "NumTargetObjects==1 || bCombineInputs==false"))
	bool bNameFromActor = true;

	/** Include the Component name in the exported mesh filename */
	UPROPERTY(EditAnywhere, Category = "File Naming", meta = (EditCondition = "NumTargetObjects==1 || bCombineInputs==false"))
	bool bAddComponentName = false;

	/** Use this string as the base filename for the exported mesh */
	UPROPERTY(EditAnywhere, Category = "File Naming", meta = (EditCondition = "bNameFromActor == false || bCombineInputs == true", EditConditionHides))
	FString BaseName = TEXT("CombinedMesh");


	// used for edit conditions
	UPROPERTY()
	int NumTargetObjects = 1;

	/** When enabled, output folder is selected using popup dialog on Export */
	UPROPERTY(EditAnywhere, Category = "Output Folder", meta = (DisplayName = "Select on Export"))
	bool bSelectFolderOnExport = true;

	/** Output Folder Path */
	UPROPERTY(EditAnywhere, Category = "Output Folder", meta=(DisplayName="Folder Path", NoResetToDefault, EditCondition = "bSelectFolderOnExport==false", EditConditionHides))
	FGSFolderProperty PathStruct = FGSFolderProperty(TEXT("C:\\"));
};



UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppExportMeshesSettings_OBJFormat : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** How to convert the source mesh to OBJ faces */
	UPROPERTY(EditAnywhere, Category = "OBJ Format Options")
	EGSExportMeshesToolTopologyMode Faces = EGSExportMeshesToolTopologyMode::Triangles;

	/** Include per-vertex colors. Split vertex colors will be uniformly averaged. */
	UPROPERTY(EditAnywhere, Category = "OBJ Format Options")
	bool bVertexColors = true;

	/** Include Split normals */
	UPROPERTY(EditAnywhere, Category = "OBJ Format Options")
	bool bNormals = true;

	/** Include UV Channel 0 */
	UPROPERTY(EditAnywhere, Category = "OBJ Format Options")
	bool bUVs = true;
};



UENUM()
enum class EGSGLBImageType : uint8
{
	/** Lossless. Larger files, exact pixels (recommended for normal/mask/data textures) */
	PNG,
	/** Lossy. Much smaller files (typically 4-6x), good for photographic base-color albedos */
	JPEG
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppExportMeshesSettings_GLBFormat : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Export Materials and Textures from the source SceneObjects (PBR base-color textures are embedded inside the GLB) */
	UPROPERTY(EditAnywhere, Category = "GLB Format Options")
	bool bMaterials = true;

	/** Image encoding used for embedded base-color textures */
	UPROPERTY(EditAnywhere, Category = "GLB Format Options", meta = (EditCondition = "bMaterials"))
	EGSGLBImageType ImageType = EGSGLBImageType::JPEG;
};



UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppExportMeshesToolActions : public UInteractiveToolPropertySet
{
	GENERATED_BODY()

public:
	TWeakObjectPtr<UGSAppExportMeshesTool> ParentTool;

	///** Export the selected mesh objects using the current Options above. Errors/Warnings will be printed to the Output Log. */
	//UFUNCTION(CallInEditor, Category = "Execute File Export", meta=(DisplayName="Export!"))
	//void ClickToExport();

	UPROPERTY(EditAnywhere, Category = "Execute")
	FGSActionButtonGroup ExportButtons;

};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppExportMeshesTool
	: public UInteractiveTool, public IInteractiveToolExclusiveToolAPI
{
	GENERATED_BODY()

public:
	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;

	virtual bool HasCancel() const override { return false; }
	virtual bool HasAccept() const override { return false; }
	virtual bool CanAccept() const override { return false; }

	void SetTargetMeshes(const TArray<UDynamicMeshSO*>& Meshes);
	void SetTargetWorld(UWorld* World) { TargetWorld = World; }

	virtual void ExecuteExport_Folder();
	virtual void ExecuteExport_File();

	virtual void ConfigurePreset(EExportPreset Preset);

public:
	UPROPERTY()
	TObjectPtr<UGSAppExportMeshesToolProperties> Settings;

	UPROPERTY()
	TObjectPtr<UGSAppExportMeshesSettings_OBJFormat> OBJSettings;

	UPROPERTY()
	TObjectPtr<UGSAppExportMeshesSettings_GLBFormat> GLBSettings;

protected:

	void UpdateVisibleSettingsForFormat();


	UPROPERTY()
	TObjectPtr<UGSAppExportMeshesToolActions> ToolActions;

	UPROPERTY()
	TArray<TObjectPtr<UDynamicMeshSO>> TargetMeshes;

	UPROPERTY()
	TWeakObjectPtr<UWorld> TargetWorld = nullptr;


	virtual void ExecuteExport_Combined(const FString& OutputBaseFolder, FString* UseFilePath, GS::GSErrorSet& Errors);
	virtual void ExecuteExport_MultiFile(const FString& OutputBaseFolder, GS::GSErrorSet& Errors);
	const FString& GetFormatExtension() const;
	const FString& GetFormatFileFilter() const;


	bool WritePolyMeshToPath(GS::PolyMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors);
	bool WriteMeshToPath_OBJ(GS::PolyMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors);
	bool WriteMeshToPath_STL(GS::PolyMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors);

	bool WriteDenseMeshToPath(GS::DenseMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors);
	bool WriteMeshToPath_OBJ(GS::DenseMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors);
	bool WriteMeshToPath_STL(GS::DenseMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors);


	TSharedPtr<FGSActionButtonTarget> ExportButtonsTarget;
	TSharedPtr<FGSActionButtonTarget> PresetButtonsTarget;
	virtual void OnExportButtonClicked(FString CommandName);
	virtual void OnPresetButtonClicked(FString CommandName);

};
