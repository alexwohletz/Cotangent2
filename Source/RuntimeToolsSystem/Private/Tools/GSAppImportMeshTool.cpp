#include "Tools/GSAppImportMeshTool.h"

#include "HAL/Platform.h"
#include "HAL/PlatformProcess.h"
#include "Core/UEVersionCompat.h"

#include "InteractiveToolManager.h"
#include "ContextObjectStore.h"
#include "ToolSetupUtil.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "ModelingOperators.h"
#include "MeshOpPreviewHelpers.h"
#include "DynamicMesh/MeshNormals.h"
#include "DynamicMesh/MeshTransforms.h"
#include "MatrixTypes.h"
#include "Quaternion.h"
#include "Polygroups/PolygroupsGenerator.h"
#include "Selections/MeshConnectedComponents.h"
#include "CompGeom/PolygonTriangulation.h"
#include "SceneQueries/SceneSnappingManager.h"
#include "DynamicMesh/Operations/MergeCoincidentMeshEdges.h"

#include "Image/ImageBuilder.h"

#include "MeshIO/OBJReader.h"
#include "MeshIO/MTLFormatData.h"
#include "MeshIO/STLReader.h"
#include "MeshIO/GLTFReader.h"
#include "MeshIO/GLBReader.h"
#include "MeshIO/GLTFFormatData.h"

#include "MeshScene/GSMaterial.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/DynamicMeshSO.h"
#ifdef LoadImage
#undef LoadImage
#endif
#include "ImageUtils.h"
#include "ImageCore.h"

#include "Utility/PlacementUtils.h"

#include "Engine/World.h"
#include "Materials/Material.h"
#include "MaterialDomain.h"
#include "Misc/FileHelper.h"

// for file picker on import
#include "Platform/GSPlatformSubsystem.h"
#include "Settings/GSPersistentUEToolSettings.h"

#include "Math/GSIndex2.h"
#include "Core/FunctionRef.h"
#include <unordered_map>

#include "GSToolsSystem.h"

#include "Util/MeshImportUtils.h"

using namespace GS;
using namespace UE::Geometry;
using namespace GSMeshImportUtils;

#define LOCTEXT_NAMESPACE "UGSAppImportMeshTool"


// Single funnel for invalidating the background import compute. Centralizes every
// "re-run the import op" call site so the relaunch behaviour lives in one place.
static void InvalidateImportCompute(UMeshOpPreviewWithBackgroundCompute* EditCompute)
{
	if (EditCompute)
		EditCompute->InvalidateResult();
}


FString UGSAppImportMeshToolBuilder::ImportStartupFileHack = TEXT("");
bool UGSAppImportMeshToolBuilder::bAutoAcceptAfterLoadHack = false;

bool UGSAppImportMeshToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return true;
}

UInteractiveTool* UGSAppImportMeshToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UGSAppImportMeshTool* Tool = NewObject<UGSAppImportMeshTool>(SceneState.ToolManager);
	Tool->SetTargetWorld(SceneState.World);

	Tool->SetEnableAutoPlacementOnLoad(false);
	Tool->SetCloseOnCancelImportDialog(true);

	if (ImportStartupFileHack.IsEmpty() == false && FPaths::FileExists(ImportStartupFileHack)) {
		Tool->SetStartupImportFilePath(ImportStartupFileHack);
		ImportStartupFileHack = TEXT("");
	}

	// Consume the one-shot auto-accept request (set by non-interactive ImportMeshFile).
	Tool->SetAutoAcceptAfterLoad(bAutoAcceptAfterLoadHack);
	bAutoAcceptAfterLoadHack = false;

	return Tool;
}

void UGSAppImportMeshToolBuilder::PostSetupTool(UInteractiveTool* BaseTool, const FToolBuilderState& SceneState) const
{
	UGSAppImportMeshTool* Tool = Cast<UGSAppImportMeshTool>(BaseTool);

	TArray<UMaterialInterface*> Materials;
	Materials.Add(GS::GetDefaultMeshMaterial());
	Tool->EditCompute->ConfigureMaterials(Materials, nullptr);

	if (UDynamicMeshComponent* DMC = Cast<UDynamicMeshComponent>(Tool->EditCompute->PreviewMesh->GetRootComponent()))
	{
		GS::ConfigureDMCForToolSystem(DMC);
	}
}



struct FGSAppImportedMeshData
{
	EGSAppImportMeshFormatType FileFormat;

	GS::OBJFormatData OBJData;
	// Flat list of all MTLMaterial records loaded from the .mtl files
	// referenced by OBJData.MTLLibs, concatenated in encounter order.
	// Material-name lookup against OBJData.Materials is a downstream concern.
	std::vector<GS::MTLMaterial> LoadedMTLMaterials;

	GS::STLReader::STLMeshData STLData;
	bool bWeldSTL = false;

	// GLTF/GLB shared data (set when FileFormat == GLTFFormat or GLBFormat).
	// GLTFRoot.RootPath is the directory the source file was loaded from, used
	// to resolve relative image URIs in materials.
	GS::GLTFFormatData::Root GLTFRoot;
	std::vector<std::vector<uint8_t>> GLTFBuffers;
	bool bWeldGLTF = false;
	bool bIgnoreGLTFColors = false;
	bool bIgnoreGLTFNormals = false;
	bool bIgnoreGLTFUVs = false;
};



class GSAppImportMeshOp : public FDynamicMeshOperator
{
public:
	virtual ~GSAppImportMeshOp() {}

	enum class EUpTransformMode
	{
		Unmodified = 0,
		YUpToZUp = 1
	};

	enum class EHandedTransformMode
	{
		Unmodified = 0,
		RHStoLHS = 1
	};


	enum class EPivotMode
	{
		Unmodified = 0,
		Center = 1,
		Base = 2
	};

	enum class EGroupLayerMode
	{
		FromFile = 0,
		PerPolygon = 1,
		ConnectedComponents = 2,
		UVIslands = 3
	};

	TSharedPtr<FGSAppImportedMeshData> SourceData;

	// Read-only access to the in-progress result mesh, intended for callers
	// (e.g. OnOpCompleted handlers) that need to inspect the mesh before
	// ExtractResult() moves it out.
	const FDynamicMesh3* GetResultMesh() const { return ResultMesh.Get(); }

	EUpTransformMode UpTransform = EUpTransformMode::Unmodified;
	EHandedTransformMode HandedTransform = EHandedTransformMode::Unmodified;
	bool bReverseOrientation = false;
	EPivotMode PivotMode = EPivotMode::Unmodified;
	EGroupLayerMode DefaultGroupLayerMode = EGroupLayerMode::FromFile;
	bool bWeldOBJ = false;

	EGSAppImportMeshSourceUnits SourceUnits = EGSAppImportMeshSourceUnits::Centimeters;
	double UserScale = 1.0;

	// Set by CalculateResultInPlace; tool pushes back into the UI when it differs from SourceUnits.
	EGSAppImportMeshSourceUnits OutputUnits = EGSAppImportMeshSourceUnits::Centimeters;
	double Scale = 1.0;

	static double GetUnitsScale(EGSAppImportMeshSourceUnits Units)
	{
		switch (Units) {
			case EGSAppImportMeshSourceUnits::Meters: return 100.0;
			case EGSAppImportMeshSourceUnits::Millimeters: return 0.1;
			case EGSAppImportMeshSourceUnits::Inches: return 2.54;
			case EGSAppImportMeshSourceUnits::Feet: return 30.48;
			default: return 1.0;
		}
	}

	FAxisAlignedBox3d ComputeRawSourceBounds() const
	{
		FAxisAlignedBox3d Bounds = FAxisAlignedBox3d::Empty();
		if (!SourceData) return Bounds;
		if (SourceData->FileFormat == EGSAppImportMeshFormatType::OBJFormat)
		{
			for (const Vector3d& v : SourceData->OBJData.VertexPositions)
				Bounds.Contain(v);
		}
		else if (SourceData->FileFormat == EGSAppImportMeshFormatType::STLFormat)
		{
			for (const GS::STLReader::STLTriangle& Tri : SourceData->STLData.Triangles)
			{
				Bounds.Contain((Vector3d)Tri.Vertex1);
				Bounds.Contain((Vector3d)Tri.Vertex2);
				Bounds.Contain((Vector3d)Tri.Vertex3);
			}
		}
		else if (SourceData->FileFormat == EGSAppImportMeshFormatType::GLTFFormat
			  || SourceData->FileFormat == EGSAppImportMeshFormatType::GLBFormat)
		{
			// Walk position accessors' min/max fields directly. The reader
			// populates these from the GLTF JSON, so we don't have to decode
			// the buffer payload just to compute the file's raw bounds.
			const GS::GLTFFormatData::Root& R = SourceData->GLTFRoot;
			for (const GS::GLTFFormatData::Mesh& M : R.meshes)
			{
				for (const GS::GLTFFormatData::Primitive& P : M.primitives)
				{
					auto it = P.attributes.find(GS::GLTFFormatData::MeshAttribute_Position);
					if (it == P.attributes.end()) continue;
					int AccIdx = it->second;
					if (AccIdx < 0 || AccIdx >= (int)R.accessors.size()) continue;
					const GS::GLTFFormatData::Accessor& A = R.accessors[AccIdx];
					if (A.min.has_value() && A.min->size() >= 3)
						Bounds.Contain(Vector3d((*A.min)[0], (*A.min)[1], (*A.min)[2]));
					if (A.max.has_value() && A.max->size() >= 3)
						Bounds.Contain(Vector3d((*A.max)[0], (*A.max)[1], (*A.max)[2]));
				}
			}
		}
		return Bounds;
	}

	virtual void CalculateResult(FProgressCancel* Progress) override
	{
		*ResultMesh = FDynamicMesh3();
		CalculateResultInPlace(*ResultMesh, Progress);
	}

	virtual bool CalculateResultInPlace(FDynamicMesh3& EditMesh, FProgressCancel* Progress)
	{
		if (SourceData == nullptr) return false;

		// CM with sub-5-unit bounds is almost always a meter-scale file mislabeled as CM.
		OutputUnits = SourceUnits;
		if (SourceUnits == EGSAppImportMeshSourceUnits::Centimeters)
		{
			FAxisAlignedBox3d RawBounds = ComputeRawSourceBounds();
			if (RawBounds.MaxDim() < 5.0)
				OutputUnits = EGSAppImportMeshSourceUnits::Meters;
		}
		Scale = UserScale * GetUnitsScale(OutputUnits);

		if (SourceData->FileFormat == EGSAppImportMeshFormatType::OBJFormat) {
			return CalculateResultInPlace_OBJ(EditMesh, Progress);
		} else if (SourceData->FileFormat == EGSAppImportMeshFormatType::STLFormat) {
			return CalculateResultInPlace_STL(EditMesh, Progress);
		} else if (SourceData->FileFormat == EGSAppImportMeshFormatType::GLTFFormat
		        || SourceData->FileFormat == EGSAppImportMeshFormatType::GLBFormat) {
			return CalculateResultInPlace_GLTF(EditMesh, Progress);
		}
		return false;
	}

	virtual bool CalculateResultInPlace_OBJ(FDynamicMesh3& EditMesh, FProgressCancel* Progress)
	{
		OBJBuildOptions Opts;
		Opts.bWeldVertices = bWeldOBJ;
		Opts.GroupMode = (EOBJGroupLayerMode)(int)DefaultGroupLayerMode;

		FDynamicMesh3 Mesh;
		if (!BuildDynamicMeshFromOBJ(SourceData->OBJData, Scale, Opts, Mesh))
			return false;

		const bool bHaveNormals =
			Mesh.HasAttributes() && Mesh.Attributes()->PrimaryNormals()->ElementCount() > 0;
		ApplyTransforms(Mesh, !bHaveNormals);

		EditMesh = MoveTemp(Mesh);
		return true;
	}

	virtual bool CalculateResultInPlace_GLTF(FDynamicMesh3& EditMesh, FProgressCancel* Progress)
	{
		int MeshIdx = -1;
		GLTFAffine WorldXForm;
		if (!FindFirstMeshInstance(SourceData->GLTFRoot, MeshIdx, WorldXForm))
			return false;

		GLTFBuildOptions Opts;
		Opts.bIgnoreColors = SourceData->bIgnoreGLTFColors;
		Opts.bIgnoreNormals = SourceData->bIgnoreGLTFNormals;
		Opts.bIgnoreUVs = SourceData->bIgnoreGLTFUVs;
		Opts.bWeldVertices = SourceData->bWeldGLTF;

		FDynamicMesh3 Mesh;
		if (!BuildDynamicMeshFromGLTFMesh(
				SourceData->GLTFRoot, SourceData->GLTFBuffers,
				MeshIdx, WorldXForm, Scale, Opts, Mesh))
			return false;

		const bool bHaveNormals =
			Mesh.HasAttributes() && Mesh.Attributes()->PrimaryNormals()->ElementCount() > 0;
		ApplyTransforms(Mesh, !bHaveNormals);

		EditMesh = MoveTemp(Mesh);
		return true;
	}


	virtual bool CalculateResultInPlace_STL(FDynamicMesh3& EditMesh, FProgressCancel* Progress)
	{
		const GS::STLReader::STLMeshData& STLData = SourceData->STLData;

		FDynamicMesh3 Mesh;

		int NumTris = STLData.Triangles.size();
		for (int k = 0; k < NumTris; ++k) {
			auto& Triangle = STLData.Triangles[k];
			int v0 = Mesh.AppendVertex((Vector3d)Triangle.Vertex1);
			int v1 = Mesh.AppendVertex((Vector3d)Triangle.Vertex2);
			int v2 = Mesh.AppendVertex((Vector3d)Triangle.Vertex3);
			Mesh.AppendTriangle(FIndex3i(v0, v1, v2));
		}

		if (SourceData->bWeldSTL) {
			FMergeCoincidentMeshEdges Welder(&Mesh);
			Welder.Apply();
			Mesh.CompactInPlace();
		}

		Mesh.EnableAttributes();

		Mesh.EnableTriangleGroups();
		const EGroupLayerMode useLayerMode = EGroupLayerMode::ConnectedComponents;		// others not supported on STL
		if (useLayerMode == EGroupLayerMode::ConnectedComponents)
		{
			FPolygroupsGenerator Generator(&Mesh);
			Generator.bApplyPostProcessing = false;
			Generator.FindPolygroupsFromConnectedTris();
		}

		ApplyTransforms(Mesh, true);

		EditMesh = MoveTemp(Mesh);

		return true;
	}

	void ApplyTransforms(FDynamicMesh3& Mesh, bool bSetToPerVertexNormals)
	{
		if (UpTransform != EUpTransformMode::Unmodified)
		{
			FAxisAlignedBox3d Bounds = Mesh.GetBounds();
			Vector3d Center = Bounds.Center();
			FTransformSRT3d Rotation = FTransformSRT3d::Identity();
			if (UpTransform == EUpTransformMode::YUpToZUp)
			{
				Rotation.SetRotation(FQuaterniond(FVector3d::UnitX(), 90.0, true));
			}
			MeshTransforms::ApplyTransform(Mesh, Rotation);
		}

		bool bFlip = bReverseOrientation;

		if (HandedTransform != EHandedTransformMode::Unmodified)
		{
			MeshTransforms::ApplyTransform(Mesh,
				[](FVector3d V) { return FVector3d(-V.X, V.Y, V.Z); },
				[](FVector3f N) { return FVector3f(-N.X, N.Y, N.Z); });
			// swapping handed-ness also swaps orientation, so we can skip invert
			bFlip = !bFlip;
		}

		if (PivotMode != EPivotMode::Unmodified)
		{
			FAxisAlignedBox3d Bounds = Mesh.GetBounds();
			Vector3d PivotPos = Bounds.Center();
			if (PivotMode == EPivotMode::Base)
				PivotPos.Z = Bounds.Min.Z;
			MeshTransforms::Translate(Mesh, -PivotPos);
		}

		if (bSetToPerVertexNormals) {
			FDynamicMeshNormalOverlay* NormalLayer = Mesh.Attributes()->PrimaryNormals();
			FMeshNormals::InitializeOverlayToPerVertexNormals(NormalLayer);
		}
	}

};



class FGSAppImportMeshOpFactory : public UE::Geometry::IDynamicMeshOperatorFactory
{
public:
	UGSAppImportMeshTool* SourceTool;
	TSharedPtr<FGSAppImportedMeshData> SourceData;

	virtual TUniquePtr<FDynamicMeshOperator> MakeNewOperator() override
	{
		TUniquePtr<GSAppImportMeshOp> NewOperator = MakeUnique<GSAppImportMeshOp>();
		NewOperator->SourceData = SourceData;
		NewOperator->SourceUnits = SourceTool->TransformOptions->SourceUnits;
		NewOperator->UserScale = SourceTool->TransformOptions->Scale;
		NewOperator->bReverseOrientation = SourceTool->TransformOptions->bInvert;
		NewOperator->PivotMode = (GSAppImportMeshOp::EPivotMode)(int)SourceTool->TransformOptions->PivotLocation;
		NewOperator->UpTransform = (GSAppImportMeshOp::EUpTransformMode)(int)SourceTool->TransformOptions->UpTransform;
		NewOperator->HandedTransform = (GSAppImportMeshOp::EHandedTransformMode)(int)SourceTool->TransformOptions->HandedTransform;
		NewOperator->DefaultGroupLayerMode = (GSAppImportMeshOp::EGroupLayerMode)(int)SourceTool->OBJFormatOptions->GroupMode;
		NewOperator->bWeldOBJ = SourceTool->OBJFormatOptions->bWeldVertices;
		NewOperator->SetResultTransform(FTransformSRT3d());
		return NewOperator;
	}
};



UGSAppImportMeshTool::UGSAppImportMeshTool()
{
	UInteractiveTool::SetToolDisplayName(LOCTEXT("ToolName", "Import Mesh"));
}

void UGSAppImportMeshTool::SetTargetWorld(UWorld* World)
{
	TargetWorld = World;
}

UWorld* UGSAppImportMeshTool::GetTargetWorld()
{
	return TargetWorld.Get();
}


void UGSAppImportMeshTool::Setup()
{
	UInteractiveTool::Setup();

	this->OperatorFactory = MakePimpl<FGSAppImportMeshOpFactory>();
	this->OperatorFactory->SourceTool = this;

	TransformOptions = NewObject<UGSAppImportMeshTool_TransformOptions>(this);
	TransformOptions->RestoreProperties(this);
	TransformOptions->WatchProperty(TransformOptions->Scale, [&](double) { InvalidateImportCompute(EditCompute); });
	TransformOptions->WatchProperty(TransformOptions->bInvert, [&](bool) { InvalidateImportCompute(EditCompute); });
	TransformOptions->WatchProperty(TransformOptions->PivotLocation, [&](EGSAppImportMeshPivotMode) { InvalidateImportCompute(EditCompute); });
	TransformOptions->WatchProperty(TransformOptions->UpTransform, [&](EGSAppImportMeshUpMode) { InvalidateImportCompute(EditCompute); });
	TransformOptions->WatchProperty(TransformOptions->HandedTransform, [&](EGSAppImportMeshHandedMode) { InvalidateImportCompute(EditCompute); });
	TransformOptions->WatchProperty(TransformOptions->SourceUnits, [&](EGSAppImportMeshSourceUnits) { InvalidateImportCompute(EditCompute); });
	AddToolPropertySource(TransformOptions);

	OBJFormatOptions = NewObject<UGSAppImportMeshTool_OBJOptions>(this);
	OBJFormatOptions->RestoreProperties(this);
	OBJFormatOptions->WatchProperty(OBJFormatOptions->bIgnoreColors, [&](bool) { UpdateImport(); });
	OBJFormatOptions->WatchProperty(OBJFormatOptions->bWeldVertices, [&](bool) { InvalidateImportCompute(EditCompute); });
	OBJFormatOptions->WatchProperty(OBJFormatOptions->GroupMode, [&](EGSAppImportMeshGroupLayerType) { InvalidateImportCompute(EditCompute); });
	AddToolPropertySource(OBJFormatOptions);
	SetToolPropertySourceEnabled(OBJFormatOptions, false);

	STLFormatOptions = NewObject<UGSAppImportMeshTool_STLOptions>(this);
	STLFormatOptions->RestoreProperties(this);
	STLFormatOptions->WatchProperty(STLFormatOptions->bWeldVertices, [&](bool) { UpdateImport(); });
	AddToolPropertySource(STLFormatOptions);
	SetToolPropertySourceEnabled(STLFormatOptions, false);

	GLTFFormatOptions = NewObject<UGSAppImportMeshTool_GLTFOptions>(this);
	GLTFFormatOptions->RestoreProperties(this);
	// bIgnoreColors/bIgnoreNormals/bIgnoreUVs gate which accessors get read from
	// the source data, so each one needs a full UpdateImport(). bWeldVertices is
	// applied during operator execution and only needs InvalidateResult().
	GLTFFormatOptions->WatchProperty(GLTFFormatOptions->bIgnoreColors, [&](bool) { UpdateImport(); });
	GLTFFormatOptions->WatchProperty(GLTFFormatOptions->bIgnoreNormals, [&](bool) { UpdateImport(); });
	GLTFFormatOptions->WatchProperty(GLTFFormatOptions->bIgnoreUVs, [&](bool) { UpdateImport(); });
	GLTFFormatOptions->WatchProperty(GLTFFormatOptions->bWeldVertices, [&](bool) { UpdateImport(); });
	AddToolPropertySource(GLTFFormatOptions);
	SetToolPropertySourceEnabled(GLTFFormatOptions, false);

	// Create the preview compute for the meshing operation
	EditCompute = NewObject<UMeshOpPreviewWithBackgroundCompute>(this);
	EditCompute->Setup(GetTargetWorld(), this->OperatorFactory.Get());
	ToolSetupUtil::ApplyRenderingConfigurationToPreview(EditCompute->PreviewMesh);

	if (UMaterial* DefaultMaterial = UMaterial::GetDefaultMaterial(MD_Surface))
	{
		ActiveMaterial = UMaterialInstanceDynamic::Create(DefaultMaterial, this);
	}
	ActiveMaterials.Add(ActiveMaterial);
	EditCompute->ConfigureMaterials(ActiveMaterials, nullptr);

	GridFrame = FFrame3d();
	EditCompute->PreviewMesh->SetTransform(GridFrame.ToFTransform());

	EditCompute->PreviewMesh->SetTangentsMode(EDynamicMeshComponentTangentsMode::NoTangents);
	EditCompute->SetVisibility(true);

	MeshElementsDisplay = NewObject<UGSAppMeshElementsVisualizerExt>(this);
	MeshElementsDisplay->CreateInWorld(GetTargetWorld(), GridFrame.ToFTransform());
	MeshElementsDisplay->SetMeshAccessFunction([this](UMeshElementsVisualizer::ProcessDynamicMeshFunc ProcessFunc) {
		EditCompute->PreviewMesh->ProcessMesh([this, &ProcessFunc](const FDynamicMesh3& Mesh)
		{
			ProcessFunc(Mesh);
		});
	});
	if (MeshElementsDisplay->Settings)
	{
		MeshElementsDisplay->Settings->WireframeColor = FColor::Black;
		MeshElementsDisplay->Settings->BoundaryEdgeColor = FColor(15, 15, 200);
	}

	CurrentLocalBounds = FAxisAlignedBox3d(FVector::Zero(), 200);
	EditCompute->OnOpCompleted.AddUObject(this, &UGSAppImportMeshTool::HandleOpCompleted);


	VisualizationOptions = NewObject<UGSAppImportMeshTool_VisualizationOptions>(this);
	VisualizationOptions->RestoreProperties(this);
	AddToolPropertySource(VisualizationOptions);
	VisualizationOptions->WatchProperty(VisualizationOptions->VisualizationMode, [this](EGSAppImportMeshVisualizationMode) { UpdateVisualizationMode(); });
	VisualizationOptions->WatchProperty(VisualizationOptions->bShowWireframe, [this](bool) { UpdateVisualizationMode(); });
	VisualizationOptions->WatchProperty(VisualizationOptions->bShowBorders, [this](bool) { UpdateVisualizationMode(); });
	VisualizationOptions->WatchProperty(VisualizationOptions->bShowUVSeams, [this](bool) { UpdateVisualizationMode(); });
	VisualizationOptions->WatchProperty(VisualizationOptions->bShowNormalSeams, [this](bool) { UpdateVisualizationMode(); });
	UpdateVisualizationMode();

	GetToolManager()->DisplayMessage(
		LOCTEXT("StartupMessage", "Click the Select File button to choose a file to import"),
		EToolMessageLevel::UserNotification);

	bool bHadStartupImport = (StartupImportFilePath.IsEmpty() == false);
	SelectFileToImport(StartupImportFilePath);

	// If the tool was started in 'load specific file' mode and the file load
	// queued a background compute, flag it so Shutdown(Accept) can wait for
	// HandleOpCompleted before extracting the result.
	if (bHadStartupImport && OperatorFactory->SourceData.IsValid())
	{
		bStartupImportPending = true;

		// Non-interactive imports arm a one-shot self-Accept that fires from OnTick once
		// this background load completes. Arming here (rather than in OnTick) guarantees we
		// don't miss the case where the load finishes on the very first tick.
		bAutoAcceptArmed = bAutoAcceptAfterLoad;
	}
}

bool UGSAppImportMeshTool::CanAccept() const
{
	return OperatorFactory->SourceData.IsValid();
}

bool UGSAppImportMeshTool::HasImportedFile() const
{
	return OperatorFactory && OperatorFactory->SourceData.IsValid();
}

void UGSAppImportMeshTool::OnTick(float DeltaTime)
{
	EditCompute->Tick(DeltaTime);

	if (bAutoPlacementPending)
		UpdateAutoPlacement();

	EditCompute->PreviewMesh->SetTransform(GridFrame.ToFTransform());

	MeshElementsDisplay->OnTick(DeltaTime);
	MeshElementsDisplay->SetTransform(GridFrame.ToFTransform());

	// Non-interactive auto-accept: once the armed startup import has finished loading
	// (bStartupImportPending cleared by HandleOpCompleted), post a one-shot self Accept.
	// Done here, after the per-tick mesh/transform updates, so the accepted result is current.
	if (bAutoAcceptArmed && !bStartupImportPending)
	{
		bAutoAcceptArmed = false;
		GetToolManager()->PostActiveToolShutdownRequest(this, EToolShutdownType::Accept);
	}
}


void UGSAppImportMeshTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	ViewState = RenderAPI->GetCameraState();
	LastViewInfo.Initialize(RenderAPI);
	bHaveViewState = true;

	if (!OperatorFactory || OperatorFactory->SourceData.IsValid() == false) return;
}


void UGSAppImportMeshTool::OnMeshUpdated()
{
	if (CurrentImportFilePath.Compare(LastFocusFilePath) != 0) {
		LastFocusFilePath = CurrentImportFilePath;
		GS::BeginFocusCamera();
	}
}


namespace
{
	UGSMaterial* MTLToGSMaterial(const GS::MTLMaterial& MTL, UObject* Outer)
	{
		UGSMaterial* GSMat = NewObject<UGSMaterial>(Outer);
		GSMat->Name = UTF8_TO_TCHAR(MTL.MaterialName.c_str());
		GSMat->MaterialType = EGSMaterialType::BaseColorOnly;
		GSMat->Metallic = MTL.bHas_Pm ? MTL.Pm : 0.0f;
		GSMat->Roughness = MTL.bHas_Pr ? MTL.Pr : 0.5f;

		if (!MTL.map_Kd.empty())
		{
			FString TexPath = UTF8_TO_TCHAR(MTL.map_Kd.c_str());
			if (FPaths::FileExists(TexPath))
			{
				FImageUtils::LoadImage(*TexPath, GSMat->BaseColor);
			}
		}
		return GSMat;
	}

	// Build a GSMaterialSet from MTL data plus a per-MaterialID UMaterialInterface
	// array suitable for ConfigureMaterials. Returns null if no usable materials.
	UGSMaterialSet* BuildMaterialsForImport(
		const FGSAppImportedMeshData& Data,
		const FDynamicMesh3& Mesh,
		UObject* Outer,
		TArray<UMaterialInterface*>& PreviewMaterialsOut)
	{
		PreviewMaterialsOut.Reset();
		if (Data.LoadedMTLMaterials.empty())
			return nullptr;

		const FDynamicMeshMaterialAttribute* MatIDAttrib =
			Mesh.HasAttributes() ? Mesh.Attributes()->GetMaterialID() : nullptr;
		if (!MatIDAttrib)
			return nullptr;

		// MTL name -> index into LoadedMTLMaterials. First occurrence wins.
		std::unordered_map<std::string, int32> MTLNameToIndex;
		for (int32 i = 0; i < (int32)Data.LoadedMTLMaterials.size(); ++i)
		{
			const std::string& Name = Data.LoadedMTLMaterials[i].MaterialName;
			if (MTLNameToIndex.find(Name) == MTLNameToIndex.end())
				MTLNameToIndex[Name] = i;
		}

		// Collect MaterialIDs actually used by the mesh.
		TSet<int32> UsedMatIDs;
		int32 MaxMatID = -1;
		for (int tid : Mesh.TriangleIndicesItr())
		{
			int32 MID = MatIDAttrib->GetValue(tid);
			if (MID >= 0)
			{
				UsedMatIDs.Add(MID);
				if (MID > MaxMatID) MaxMatID = MID;
			}
		}
		if (UsedMatIDs.Num() == 0 || MaxMatID < 0)
			return nullptr;

		const auto& OBJMaterials = Data.OBJData.Materials;

		// Map mesh MaterialID -> index into LoadedMTLMaterials. Multiple mesh IDs
		// may resolve to the same MTL entry (de-dup by name).
		TMap<int32, int32> MeshIDToMTLIdx;
		TSet<int32> UniqueMTLIndices;
		for (int32 MID : UsedMatIDs)
		{
			if (MID < 0 || MID >= (int32)OBJMaterials.size())
				continue;
			const std::string& MatName = OBJMaterials[MID].MaterialName;
			auto found = MTLNameToIndex.find(MatName);
			if (found == MTLNameToIndex.end())
				continue;
			MeshIDToMTLIdx.Add(MID, found->second);
			UniqueMTLIndices.Add(found->second);
		}
		if (UniqueMTLIndices.Num() == 0)
			return nullptr;

		// Convert each unique MTLMaterial to a GSMaterial; build set + per-set
		// MID instance. MTLIdx -> index into MaterialSet->Materials.
		UGSMaterialSet* MaterialSet = NewObject<UGSMaterialSet>(Outer);
		TMap<int32, int32> MTLIdxToGSIdx;
		TArray<UMaterialInterface*> GSMaterialInstances;
		for (int32 MTLIdx : UniqueMTLIndices)
		{
			UGSMaterial* GSMat = MTLToGSMaterial(Data.LoadedMTLMaterials[MTLIdx], MaterialSet);
			int32 GSIdx = MaterialSet->Materials.Add(GSMat);
			MTLIdxToGSIdx.Add(MTLIdx, GSIdx);
			UMaterialInterface* MID = UGSSceneSubsystem::Get()->CreateMaterialInstance(GSMat);
			GSMaterialInstances.Add(MID ? MID : GS::GetDefaultMeshMaterial());
		}
		if (MaterialSet->Materials.Num() == 0)
			return nullptr;

		// PreviewMesh uses MaterialID directly as a slot index, so the array
		// must cover [0..MaxMatID]. Unused slots get the default material.
		UMaterialInterface* DefaultMat = GS::GetDefaultMeshMaterial();
		PreviewMaterialsOut.Init(DefaultMat, MaxMatID + 1);
		for (const TPair<int32, int32>& Pair : MeshIDToMTLIdx)
		{
			if (const int32* GSIdxPtr = MTLIdxToGSIdx.Find(Pair.Value))
				PreviewMaterialsOut[Pair.Key] = GSMaterialInstances[*GSIdxPtr];
		}

		return MaterialSet;
	}


}


void UGSAppImportMeshTool::HandleOpCompleted(const FDynamicMeshOperator* OpBase)
{
	bStartupImportPending = false;

	MeshElementsDisplay->NotifyMeshChanged();

	CurrentLocalBounds = FAxisAlignedBox3d(FVector::Zero(), 200);

	const GSAppImportMeshOp* Op = static_cast<const GSAppImportMeshOp*>(OpBase);
	const FDynamicMesh3* ResultMesh = Op ? Op->GetResultMesh() : nullptr;

	if (Op && ResultMesh)
	{
		CurrentLocalBounds = ResultMesh->GetBounds();

		// Only rebuild materials when the source data has actually changed,
		// not on every Op completion (transform tweaks reuse the same data).
		if (Op->SourceData.IsValid() && MaterialsBuiltForGenerationID != ImportGenerationID)
		{
			MaterialsBuiltForGenerationID = ImportGenerationID;

			TArray<UMaterialInterface*> PreviewMaterials;
			// Outer to the SceneSubsystem so the MaterialSet outlives this Tool when transferred to the SO.
			const EGSAppImportMeshFormatType Fmt = Op->SourceData->FileFormat;
			if (Fmt == EGSAppImportMeshFormatType::GLTFFormat || Fmt == EGSAppImportMeshFormatType::GLBFormat)
			{
				LoadedMaterialSet = GSMeshImportUtils::BuildMaterialsForImport_GLTF(
					Op->SourceData->GLTFRoot, Op->SourceData->GLTFBuffers,
					*ResultMesh, UGSSceneSubsystem::Get(), PreviewMaterials);
			}
			else
			{
				LoadedMaterialSet = BuildMaterialsForImport(
					*Op->SourceData, *ResultMesh, UGSSceneSubsystem::Get(), PreviewMaterials);
			}

			if (LoadedMaterialSet && PreviewMaterials.Num() > 0)
			{
				EditCompute->ConfigureMaterials(PreviewMaterials, nullptr);
			}
			else
			{
				// No usable MTL materials — fall back to the default.
				EditCompute->ConfigureMaterials(ActiveMaterials, nullptr);
			}
		}

		if (Op->OutputUnits != TransformOptions->SourceUnits)
		{
			TransformOptions->SourceUnits = Op->OutputUnits;
		}
	}

	OnMeshUpdated();
	if (OnImportedMeshChangedFunc)
		OnImportedMeshChangedFunc();
}


void UGSAppImportMeshTool::UpdateVisualizationMode()
{
	if (MeshElementsDisplay->Settings)
	{
		MeshElementsDisplay->Settings->bShowWireframe = VisualizationOptions->bShowWireframe;
		MeshElementsDisplay->Settings->bShowBorders = VisualizationOptions->bShowBorders;
		MeshElementsDisplay->Settings->bShowUVSeams = VisualizationOptions->bShowUVSeams;
		MeshElementsDisplay->Settings->bShowNormalSeams = VisualizationOptions->bShowNormalSeams;
		MeshElementsDisplay->ForceSettingsModified();
	}

	if (CurVisualizationMode == VisualizationOptions->VisualizationMode) return;

	UDynamicMeshComponent* DMComponent = Cast<UDynamicMeshComponent>(EditCompute->PreviewMesh->GetRootComponent());

	if (CurVisualizationMode != EGSAppImportMeshVisualizationMode::Shaded)
	{
		DMComponent->SetColorOverrideMode(EDynamicMeshComponentColorOverrideMode::None);
	}

	CurVisualizationMode = VisualizationOptions->VisualizationMode;
	if (CurVisualizationMode == EGSAppImportMeshVisualizationMode::VertexColors)
	{
		DMComponent->SetColorOverrideMode(EDynamicMeshComponentColorOverrideMode::VertexColors);
	}
	else if (CurVisualizationMode == EGSAppImportMeshVisualizationMode::Polygroups)
	{
		DMComponent->SetColorOverrideMode(EDynamicMeshComponentColorOverrideMode::Polygroups);
	}
}




void UGSAppImportMeshTool::UpdateAutoPlacement()
{
	if (bAutoPlacementPending == false)
		return;
	if (bHaveViewState == false)
		return;

	auto SnapFunc = [this](FVector Position)
	{
		FToolContextSnappingConfiguration SnapConfig = GetToolManager()->GetContextQueriesAPI()->GetCurrentSnappingSettings();
		if (SnapConfig.bEnablePositionGridSnapping)
		{
			USceneSnappingManager* SnapManager = USceneSnappingManager::Find(GetToolManager());
			FSceneSnapQueryRequest Request;
			Request.RequestType = ESceneSnapQueryType::Position;
			Request.TargetTypes = ESceneSnapQueryTargetType::Grid;
			Request.Position = Position;
			TArray<FSceneSnapQueryResult> Results;
			if (SnapManager->ExecuteSceneSnapQuery(Request, Results))
				return Results[0].Position;
		}
		return Position;
	};

	AxisBox3d PlaceBounds = (GS::AxisBox3d)CurrentLocalBounds;
	Vector3d PlaceOrigin = PlaceBounds.BaseZ();
	FVector InitialPosition = GS::FindInitialPlacementPositionFromViewInfo(ViewState, LastViewInfo, GetTargetWorld(), PlaceBounds, PlaceOrigin, SnapFunc);

	GridFrame = FFrame3d(InitialPosition);

	if (TransformOptions->bAutoPosition == false)
		bAutoPlacementPending = false;
}



void UGSAppImportMeshTool::SelectFileToImport(FString UseSpecificFile)
{
	SetToolPropertySourceEnabled(OBJFormatOptions, false);
	SetToolPropertySourceEnabled(STLFormatOptions, false);
	SetToolPropertySourceEnabled(GLTFFormatOptions, false);

	TArray<FString> OpenFiles;
	if (UseSpecificFile.IsEmpty() || FPaths::FileExists(UseSpecificFile) == false)
	{
		FString DefaultPath = UGSPersistentUEToolSettings::GetLastMeshImportFolder();
		FString MeshFilterType = TEXT("Supported Types (*.obj, *.stl, *.gltf, *.glb)|*.obj;*.stl;*.gltf;*.glb|OBJ File (*.obj)|*.obj|STL File (*.stl)|*.stl|glTF File (*.gltf)|*.gltf|GLB File (*.glb)|*.glb|All Files (*.*)|*.*");
		FString FileTypeFilter = MeshFilterType;

		int OutFilterIndex = -1;

		bool bSelected = UGSPlatformSubsystem::GetPlatformAPI().ShowModalOpenFilesDialog(
			TEXT("Select File to Import"), DefaultPath, TEXT(""), FileTypeFilter, OpenFiles, OutFilterIndex);
		if (!bSelected) {
			if (bCloseToolOnImportDialogCancel)
				GetToolManager()->PostActiveToolShutdownRequest(this, EToolShutdownType::Cancel);
			return;
		}
	}
	else
		OpenFiles.Add(UseSpecificFile);


	bool bModified = false;
	CurrentImportFilePath = OpenFiles[0];
	FString Extension = FPaths::GetExtension(CurrentImportFilePath);
	if (Extension.Compare(TEXT("obj"), ESearchCase::IgnoreCase) == 0)
	{
		ImportType = EGSAppImportMeshFormatType::OBJFormat;
		bModified = UpdateImport();
		if (bModified)
			SetToolPropertySourceEnabled(OBJFormatOptions, true);
	}
	else if (Extension.Compare(TEXT("stl"), ESearchCase::IgnoreCase) == 0)
	{
		ImportType = EGSAppImportMeshFormatType::STLFormat;
		bModified = UpdateImport();
		if (bModified)
			SetToolPropertySourceEnabled(STLFormatOptions, true);
	}
	else if (Extension.Compare(TEXT("gltf"), ESearchCase::IgnoreCase) == 0
		  || Extension.Compare(TEXT("glb"), ESearchCase::IgnoreCase) == 0)
	{
		ImportType = (Extension.Compare(TEXT("gltf"), ESearchCase::IgnoreCase) == 0)
			? EGSAppImportMeshFormatType::GLTFFormat
			: EGSAppImportMeshFormatType::GLBFormat;
		// glTF defines a right-handed, Y-up coordinate system with meters as the
		// canonical unit. Reset the Transform options to those defaults at
		// load-time so the model comes in with a sensible orientation; the user
		// can still override afterwards.
		TransformOptions->UpTransform = EGSAppImportMeshUpMode::YUpToZUp;
		TransformOptions->HandedTransform = EGSAppImportMeshHandedMode::RHStoLHS;
		TransformOptions->SourceUnits = EGSAppImportMeshSourceUnits::Meters;
		// gltf cannot represent shared vertices, assume we want to weld
		GLTFFormatOptions->bWeldVertices = true;
		bModified = UpdateImport();
		if (bModified)
			SetToolPropertySourceEnabled(GLTFFormatOptions, true);
	}

	if (bModified)
	{
		CurrentImportName = FPaths::GetBaseFilename(FPaths::GetCleanFilename(CurrentImportFilePath));

		if (bEnableAutoPlacementOnLoad)
			bAutoPlacementPending = true;

		UGSPersistentUEToolSettings::AddFileToRecentMeshImportsList(CurrentImportFilePath);
	}

	if (UseSpecificFile.IsEmpty())
		UGSPersistentUEToolSettings::SetLastMeshImportFolder(FPaths::GetPath(CurrentImportFilePath));
}



bool UGSAppImportMeshTool::UpdateImport()
{
	bool bUpdated = false;
	if (ImportType == EGSAppImportMeshFormatType::OBJFormat)
	{
		bUpdated = UpdateImport_OBJ();
	}
	else if (ImportType == EGSAppImportMeshFormatType::STLFormat)
	{
		bUpdated = UpdateImport_STL();
	}
	else if (ImportType == EGSAppImportMeshFormatType::GLTFFormat)
	{
		bUpdated = UpdateImport_GLTF();
	}
	else if (ImportType == EGSAppImportMeshFormatType::GLBFormat)
	{
		bUpdated = UpdateImport_GLB();
	}

	if (bUpdated)
	{
		InvalidateImportCompute(EditCompute);
	}

	return bUpdated;
}


bool UGSAppImportMeshTool::UpdateImport_OBJ()
{
	std::string StdStringPath(TCHAR_TO_UTF8(*CurrentImportFilePath));

	GS::OBJReader::ReadOptions Options;
	GS::OBJFormatData OBJData;
	bool bReadOK = GS::OBJReader::ReadOBJ(StdStringPath, OBJData, Options);

	if (bReadOK)
	{
		TSharedPtr<FGSAppImportedMeshData> ImportData = MakeShared<FGSAppImportedMeshData>();

		// MTL paths in the OBJ are typically relative to the OBJ's directory.
		FString OBJFolder = FPaths::GetPath(CurrentImportFilePath);
		for (const std::string& MTLLibName : OBJData.MTLLibs)
		{
			FString MTLRelPath = UTF8_TO_TCHAR(MTLLibName.c_str());
			FString MTLFullPath = FPaths::IsRelative(MTLRelPath)
				? FPaths::Combine(OBJFolder, MTLRelPath)
				: MTLRelPath;
			std::string MTLStdPath(TCHAR_TO_UTF8(*MTLFullPath));

			GS::MTLFormatData MTLData;
			if (GS::OBJReader::ReadMTL(MTLStdPath, MTLData))
			{
				// Texture paths in .mtl are relative to the .mtl's directory.
				// Resolve to absolute now so downstream consumers don't need
				// to know which .mtl each material came from.
				FString MTLFolder = FPaths::GetPath(MTLFullPath);
				auto ResolveTexPath = [&](std::string& MapField) {
					if (MapField.empty()) return;
					FString RelPath = UTF8_TO_TCHAR(MapField.c_str());
					FString FullPath = FPaths::IsRelative(RelPath)
						? FPaths::Combine(MTLFolder, RelPath)
						: RelPath;
					MapField = std::string(TCHAR_TO_UTF8(*FullPath));
				};
				for (GS::MTLMaterial& Mat : MTLData.Materials)
					ResolveTexPath(Mat.map_Kd);

				ImportData->LoadedMTLMaterials.insert(
					ImportData->LoadedMTLMaterials.end(),
					std::make_move_iterator(MTLData.Materials.begin()),
					std::make_move_iterator(MTLData.Materials.end()));
			}
		}

		ImportData->OBJData = MoveTemp(OBJData);
		ImportData->FileFormat = EGSAppImportMeshFormatType::OBJFormat;
		this->OperatorFactory->SourceData = ImportData;
		ImportGenerationID++;
		return true;
	}

	return false;
}


bool UGSAppImportMeshTool::UpdateImport_STL()
{
	std::string StdStringPath(TCHAR_TO_UTF8(*CurrentImportFilePath));

	GS::STLReader::STLMeshData STLData;
	bool bReadOK = GS::STLReader::ReadSTL(StdStringPath, STLData);
	if (bReadOK)
	{
		TSharedPtr<FGSAppImportedMeshData> ImportData = MakeShared<FGSAppImportedMeshData>();
		ImportData->FileFormat = EGSAppImportMeshFormatType::STLFormat;
		ImportData->STLData = MoveTemp(STLData);
		ImportData->bWeldSTL = STLFormatOptions->bWeldVertices;
		this->OperatorFactory->SourceData = ImportData;
		ImportGenerationID++;
		return true;
	}

	return false;
}


// Shared payload-build step for GLTF + GLB: takes an already-populated Root +
// per-buffer blobs, wraps them in FGSAppImportedMeshData, and pushes to the
// operator factory. Returns true on success.
namespace
{
	bool FinalizeGLTFImport(
		UGSAppImportMeshTool* Tool,
		FGSAppImportMeshOpFactory& Factory,
		GS::GLTFFormatData::Root&& InRoot,
		std::vector<std::vector<uint8_t>>&& InBuffers,
		EGSAppImportMeshFormatType FileFormat,
		const UGSAppImportMeshTool_GLTFOptions* Opts,
		int32& InOutImportGenerationID)
	{
		TSharedPtr<FGSAppImportedMeshData> ImportData = MakeShared<FGSAppImportedMeshData>();
		ImportData->FileFormat = FileFormat;
		ImportData->GLTFRoot = MoveTemp(InRoot);
		ImportData->GLTFBuffers = MoveTemp(InBuffers);
		ImportData->bWeldGLTF = Opts->bWeldVertices;
		ImportData->bIgnoreGLTFColors = Opts->bIgnoreColors;
		ImportData->bIgnoreGLTFNormals = Opts->bIgnoreNormals;
		ImportData->bIgnoreGLTFUVs = Opts->bIgnoreUVs;
		Factory.SourceData = ImportData;
		InOutImportGenerationID++;
		return true;
	}
}


bool UGSAppImportMeshTool::UpdateImport_GLTF()
{
	std::string StdStringPath(TCHAR_TO_UTF8(*CurrentImportFilePath));

	GS::GLTFFormatData::Root R;
	std::vector<std::vector<uint8_t>> Buffers;
	GS::GLTFReader::ReadOptions Options;
	Options.bNormals = !GLTFFormatOptions->bIgnoreNormals;
	Options.bUVs = !GLTFFormatOptions->bIgnoreUVs;
	if (!GS::GLTFReader::ReadGLTF(StdStringPath, R, Buffers, Options))
		return false;

	return FinalizeGLTFImport(this, *this->OperatorFactory, MoveTemp(R), MoveTemp(Buffers),
		EGSAppImportMeshFormatType::GLTFFormat, GLTFFormatOptions, ImportGenerationID);
}


bool UGSAppImportMeshTool::UpdateImport_GLB()
{
	std::string StdStringPath(TCHAR_TO_UTF8(*CurrentImportFilePath));

	GS::GLTFFormatData::Root R;
	std::vector<std::vector<uint8_t>> Buffers;
	GS::GLBReader::ReadOptions Options;
	Options.bNormals = !GLTFFormatOptions->bIgnoreNormals;
	Options.bUVs = !GLTFFormatOptions->bIgnoreUVs;
	if (!GS::GLBReader::ReadGLB(StdStringPath, R, Buffers, Options))
		return false;

	return FinalizeGLTFImport(this, *this->OperatorFactory, MoveTemp(R), MoveTemp(Buffers),
		EGSAppImportMeshFormatType::GLBFormat, GLTFFormatOptions, ImportGenerationID);
}



void UGSAppImportMeshTool::Shutdown(EToolShutdownType ShutdownType)
{
	TransformOptions->SaveProperties(this);
	OBJFormatOptions->SaveProperties(this);
	STLFormatOptions->SaveProperties(this);
	GLTFFormatOptions->SaveProperties(this);
	VisualizationOptions->SaveProperties(this);

	MeshElementsDisplay->Disconnect();

	if (EditCompute != nullptr)
	{
		// On Accept, if the startup-import background load hasn't finished
		// yet, drive Tick ourselves until HandleOpCompleted clears the flag.
		// EditCompute->Shutdown() cancels the running op rather than waiting,
		// so without this we'd lose the imported mesh.
		if (ShutdownType == EToolShutdownType::Accept)
		{
			while (bStartupImportPending)
			{
				EditCompute->Tick(0.0f);
				FPlatformProcess::Sleep(0.001f);
			}
		}

		FDynamicMeshOpResult ComputeResult = EditCompute->Shutdown();
		EditCompute->ClearOpFactory();
		EditCompute->OnOpCompleted.RemoveAll(this);
		EditCompute = nullptr;

		if (ShutdownType == EToolShutdownType::Accept)
		{
			FString UseName = CurrentImportName;
			if (UseName.Len() == 0)
				UseName = TEXT("Mesh");

			GS::BeginChanges(LOCTEXT("ImportMesh", "Import Mesh"));

			UWorld* UseWorld = GetTargetWorld();
			FTransform UseTransform = GridFrame.ToFTransform();
			UDynamicMeshSO* NewSO = UGSSceneSubsystem::Get()->CreateNewMeshSceneObject([&](UDynamicMeshSO& InitSO) {
				InitSO.Initialize(UseWorld, MoveTemp(*ComputeResult.Mesh));
				InitSO.EditName([&](FGSObjectName& Name) {
					Name.SetBaseName(UseName);
				});
				InitSO.SetTransform(UseTransform);
			});

			if (NewSO != nullptr)
			{
				if (LoadedMaterialSet != nullptr)
				{
					NewSO->SetMaterialSet(LoadedMaterialSet);
				}
				UGSSceneSubsystem::Get()->SetSelected(NewSO);
			}

			GS::EndChanges();
		}
	}
}



bool UGSAppImportMeshTool::SupportsWorldSpaceFocusBox()
{
	return true;
}


FBox UGSAppImportMeshTool::GetWorldSpaceFocusBox()
{
	FAxisAlignedBox3d WorldBox = FAxisAlignedBox3d::Empty();
	for (int j = 0; j < 8; ++j)
		WorldBox.Contain(GridFrame.FromFramePoint(CurrentLocalBounds.GetCorner(j)));
	return (FBox)WorldBox;
}


bool UGSAppImportMeshTool::SupportsWorldSpaceFocusPoint()
{
	return false;
}
bool UGSAppImportMeshTool::GetWorldSpaceFocusPoint(const FRay& WorldRay, FVector& PointOut)
{
	return false;
}



#undef LOCTEXT_NAMESPACE
