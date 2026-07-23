#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "InteractiveToolQueryInterfaces.h"
#include "DynamicMesh/MeshSharingUtil.h"
#include "Drawing/MeshElementsVisualizer.h"
#include "FrameTypes.h"
#include "Utility/CameraUtils.h"

#include "GSAppImportMeshTool.generated.h"

class UWorld;
class UPreviewMesh;
class UMeshOpPreviewWithBackgroundCompute;
class FGSAppImportMeshOpFactory;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UGSMaterialSet;
namespace UE::Geometry { class FDynamicMeshOperator; }


UENUM()
enum class EGSAppImportMeshFormatType : uint8
{
	OBJFormat,
	STLFormat,
	GLTFFormat,
	GLBFormat
};

UENUM()
enum class EGSAppImportMeshGroupLayerType : uint8
{
	/** Derive Polygroups from grouping information detected in the imported file */
	FromFile = 0,
	/** Set a new Polygroup for each input Polygon */
	PerPolygon = 1,
	/** Set a new Polygroup for each Connected Component */
	ConnectedComponents = 2,
	/** Set a new Polygroup for each UV Island */
	UVIslands = 3
};

UENUM()
enum class EGSAppImportMeshVisualizationMode : uint8
{
	Shaded,
	VertexColors,
	Polygroups
};

UENUM()
enum class EGSAppImportMeshSourceUnits : uint8
{
	Centimeters = 0,
	Meters = 1,
	Millimeters = 2,
	Inches = 3,
	Feet = 4
};

UENUM()
enum class EGSAppImportMeshPivotMode : uint8
{
	/** Keep the pivot location from the source file */
	FromFile = 0,
	/** Transform the mesh so that the pivot location is at the bounding-box center */
	Center = 1,
	/** Transform the mesh so that the pivot location is at the bounding-box center-base */
	Base = 2
};

UENUM()
enum class EGSAppImportMeshUpMode : uint8
{
	/** do not apply any up-axis transform, assume the source file is Z-up */
	Unmodified = 0,
	/** Assume the source file is Y-up and convert to Z-up */
	YUpToZUp = 1
};

UENUM()
enum class EGSAppImportMeshHandedMode : uint8
{
	/** Do not apply any handedness-transform, assume the source file is Left-Handed (LHS) */
	Unmodified = 0,
	/** Assume the source file is Right-handed (RHS) and convert to Unreal Left-Handed (LHS) */
	RHStoLHS = 1
};



UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppImportMeshTool_OBJOptions : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Discard per-vertex colors in the OBJ file, if they are available */
	UPROPERTY(EditAnywhere, Category = "OBJ Options")
	bool bIgnoreColors = false;

	/** Merge coincident boundary edges after import (welds duplicate vertices) */
	UPROPERTY(EditAnywhere, Category = "OBJ Options")
	bool bWeldVertices = false;

	/** How should the Polygroups on the mesh asset be determined */
	UPROPERTY(EditAnywhere, Category = "OBJ Options")
	EGSAppImportMeshGroupLayerType GroupMode = EGSAppImportMeshGroupLayerType::FromFile;
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppImportMeshTool_STLOptions : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Weld imported mesh vertices */
	UPROPERTY(EditAnywhere, Category = "STL Options")
	bool bWeldVertices = true;
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppImportMeshTool_GLTFOptions : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Discard per-vertex colors in the source file, if they are present */
	UPROPERTY(EditAnywhere, Category = "GLTF Options")
	bool bIgnoreColors = false;

	/** Discard per-vertex normals from the source file (recompute from triangles) */
	UPROPERTY(EditAnywhere, Category = "GLTF Options")
	bool bIgnoreNormals = false;

	/** Discard UVs from the source file */
	UPROPERTY(EditAnywhere, Category = "GLTF Options")
	bool bIgnoreUVs = false;

	/** Merge coincident boundary edges after import (welds duplicate vertices) */
	UPROPERTY(EditAnywhere, Category = "GLTF Options")
	bool bWeldVertices = false;
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppImportMeshTool_TransformOptions : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Up-Axis Transform applied to the imported file (Unreal is Z-up) */
	UPROPERTY(EditAnywhere, Category = "Transform", meta=(DisplayName="Up Axis"))
	EGSAppImportMeshUpMode UpTransform = EGSAppImportMeshUpMode::Unmodified;

	/** Handedness Transform applied to the imported file (Unreal is Left-Handed, most other 3D software is Right-Handed) */
	UPROPERTY(EditAnywhere, Category = "Transform", meta=(DisplayName="Handedness"))
	EGSAppImportMeshHandedMode HandedTransform = EGSAppImportMeshHandedMode::RHStoLHS;

	/**
	 * Invert the orientation of the imported mesh (vertex order in each triangle, and direction of normals).
	 * This will be necessary if external file has Right-Handed orientation.
	 * However, the Handedness setting will invert the interpretaion of this flag
	 */
	UPROPERTY(EditAnywhere, Category = "Transform")
	bool bInvert = true;

	/** Units of source file, will be converted to UE units (centimeters) */
	UPROPERTY(EditAnywhere, Category = "Transform")
	EGSAppImportMeshSourceUnits SourceUnits = EGSAppImportMeshSourceUnits::Centimeters;

	/** Scale applied to the imported mesh */
	UPROPERTY(EditAnywhere, Category = "Transform")
	double Scale = 1.0;

	/** Set the Pivot Location of the imported mesh */
	UPROPERTY(EditAnywhere, Category = "Transform")
	EGSAppImportMeshPivotMode PivotLocation = EGSAppImportMeshPivotMode::FromFile;

	UPROPERTY(meta = (TransientToolProperty))
	bool bAutoPosition = false;

	UPROPERTY(meta = (TransientToolProperty))
	bool bPlacementIsLocked = false;
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppImportMeshTool_VisualizationOptions : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = "Visualization")
	EGSAppImportMeshVisualizationMode VisualizationMode = EGSAppImportMeshVisualizationMode::Shaded;

	UPROPERTY(EditAnywhere, Category = "Visualization")
	bool bShowWireframe = false;

	UPROPERTY(EditAnywhere, Category = "Visualization")
	bool bShowBorders = true;

	UPROPERTY(EditAnywhere, Category = "Visualization")
	bool bShowUVSeams = false;

	UPROPERTY(EditAnywhere, Category = "Visualization")
	bool bShowNormalSeams = false;
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppMeshElementsVisualizerExt : public UMeshElementsVisualizer
{
	GENERATED_BODY()
public:
	void ForceSettingsModified() { bSettingsModified = true; }
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppImportMeshToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

public:
	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
	virtual void PostSetupTool(UInteractiveTool* Tool, const FToolBuilderState& SceneState) const override;

	// value will be used for one BuildTool invocation and then cleared
	static FString ImportStartupFileHack;

	// value will be used for one BuildTool invocation and then cleared. Set true by
	// non-interactive ImportMeshFile() so the built tool auto-Accepts after load.
	static bool bAutoAcceptAfterLoadHack;
};


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppImportMeshTool
	: public UInteractiveTool, public IInteractiveToolCameraFocusAPI
{
	GENERATED_BODY()
public:

	UGSAppImportMeshTool();

	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void OnTick(float DeltaTime) override;
	virtual void Render(IToolsContextRenderAPI* RenderAPI) override;


	virtual bool HasCancel() const override { return true; }
	virtual bool HasAccept() const override { return true; }
	virtual bool CanAccept() const override;

public:
	void SetTargetWorld(UWorld* World);
	UWorld* GetTargetWorld();

	virtual void SelectFileToImport(FString UseSpecificFile = TEXT(""));

	// IInteractiveToolCameraFocusAPI implementation
	virtual bool SupportsWorldSpaceFocusBox() override;
	virtual FBox GetWorldSpaceFocusBox() override;
	virtual bool SupportsWorldSpaceFocusPoint() override;
	virtual bool GetWorldSpaceFocusPoint(const FRay& WorldRay, FVector& PointOut) override;

	// if set, tool will load this file on startup. Note that if you immediate Accept() the tool,
	// it may not have had time to finish loading. In this case Shutdown() will currently block
	// the game thread until loading finishes (via bStartupImportPending).
	virtual void SetStartupImportFilePath(FString Path) { StartupImportFilePath = Path; }

	virtual void SetEnableAutoPlacementOnLoad(bool bEnable) { bEnableAutoPlacementOnLoad = bEnable; }
	virtual void SetCloseOnCancelImportDialog(bool bEnable) { bCloseToolOnImportDialogCancel = bEnable; }

	// When enabled (used by non-interactive ImportMeshFile), the tool posts a self Accept
	// shutdown from OnTick once the startup background import finishes loading. This avoids
	// the crash from an external Accept (e.g. an end-of-frame action) racing ahead of the
	// async import. No effect unless the tool was started with a StartupImportFilePath.
	virtual void SetAutoAcceptAfterLoad(bool bEnable) { bAutoAcceptAfterLoad = bEnable; }

	FString GetCurrentFilePath() const { return CurrentImportFilePath; }

	EGSAppImportMeshFormatType GetActiveImportType() const { return ImportType; }
	bool HasImportedFile() const;

	TFunction<void(void)> OnImportedMeshChangedFunc;

	FString LastFocusFilePath = "";
	void OnMeshUpdated();

public:

	UPROPERTY()
	TObjectPtr<UGSAppImportMeshTool_TransformOptions> TransformOptions;

	UPROPERTY()
	TObjectPtr<UGSAppImportMeshTool_OBJOptions> OBJFormatOptions;

	UPROPERTY()
	TObjectPtr<UGSAppImportMeshTool_STLOptions> STLFormatOptions;

	UPROPERTY()
	TObjectPtr<UGSAppImportMeshTool_GLTFOptions> GLTFFormatOptions;

	UPROPERTY()
	TObjectPtr<UMeshOpPreviewWithBackgroundCompute> EditCompute = nullptr;

	UPROPERTY()
	TObjectPtr<UGSAppImportMeshTool_VisualizationOptions> VisualizationOptions;

protected:

	UPROPERTY()
	TWeakObjectPtr<UWorld> TargetWorld = nullptr;

	UPROPERTY()
	TObjectPtr<UGSAppMeshElementsVisualizerExt> MeshElementsDisplay;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> ActiveMaterial = nullptr;

	TArray<TObjectPtr<UMaterialInterface>> ActiveMaterials;

	UPROPERTY()
	TObjectPtr<UGSMaterialSet> LoadedMaterialSet = nullptr;

	int32 ImportGenerationID = 0;
	int32 MaterialsBuiltForGenerationID = -1;

	void HandleOpCompleted(const UE::Geometry::FDynamicMeshOperator* Op);

	EGSAppImportMeshVisualizationMode CurVisualizationMode = EGSAppImportMeshVisualizationMode::Shaded;
	virtual void UpdateVisualizationMode();

	UE::Geometry::FFrame3d GridFrame;

	UE::Geometry::FAxisAlignedBox3d CurrentLocalBounds;

	TPimplPtr<FGSAppImportMeshOpFactory> OperatorFactory;
	friend class FGSAppImportMeshOpFactory;

	bool bCloseToolOnImportDialogCancel = false;

	FString StartupImportFilePath;
	FString CurrentImportFilePath;
	FString CurrentImportName;
	EGSAppImportMeshFormatType ImportType;
	bool UpdateImport();
	bool UpdateImport_OBJ();
	bool UpdateImport_STL();
	bool UpdateImport_GLTF();
	bool UpdateImport_GLB();


	FViewCameraState ViewState;
	GS::FViewProjectionInfo LastViewInfo;
	bool bHaveViewState = false;

	bool bEnableAutoPlacementOnLoad = true;
	bool bAutoPlacementPending = false;
	bool bAutoPlacementLocked = false;
	void UpdateAutoPlacement();

	// Set in Setup() when started with a StartupImportFilePath and the file
	// successfully kicks off a background load. Cleared in HandleOpCompleted.
	// Shutdown(Accept) spins the EditCompute Tick until this clears, so external
	// callers that Accept immediately after Setup don't lose the imported mesh.
	bool bStartupImportPending = false;

	// Requested via SetAutoAcceptAfterLoad (non-interactive import). When a startup
	// import is actually in flight, Setup() arms bAutoAcceptArmed; OnTick then posts a
	// one-shot self Accept once bStartupImportPending clears.
	bool bAutoAcceptAfterLoad = false;
	bool bAutoAcceptArmed = false;

};
