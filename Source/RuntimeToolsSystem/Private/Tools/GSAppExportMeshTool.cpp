// Copyright Gradientspace Corp. All Rights Reserved.

#include "Tools/GSAppExportMeshTool.h"
#include "InteractiveToolManager.h"

#include "DynamicMesh/MeshTransforms.h"
#include "DynamicMeshEditor.h"

#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/GSMaterial.h"

#include "Utility/GSUEMeshUtil.h"
#include "Mesh/PolyMesh.h"
#include "Core/TextIO.h"
#include "MeshIO/OBJWriter.h"

#include "GameFramework/Actor.h"
#include "Components/PrimitiveComponent.h"

// for directory picker on export
#include "Platform/GSPlatformSubsystem.h"
#include "Settings/GSPersistentUEToolSettings.h"

#include "Settings/GSToolSubsystem.h"

#include "Util/MeshExportUtils.h"


using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UGSAppExportMeshesTool"


namespace
{
	// Collect DynamicMeshSO export targets: prefer the active selection, but fall back
	// to every DynamicMeshSO in the scene when no DynamicMeshSO is currently selected.
	// This lets the user invoke Export Meshes without having to select anything first.
	void GatherExportTargets(TArray<UDynamicMeshSO*>& OutTargets)
	{
		OutTargets.Reset();
		UGSSceneSubsystem* Scene = UGSSceneSubsystem::Get();
		if (Scene == nullptr) return;

		for (UGSSceneObject* SO : Scene->GetSelectionRef()) {
			if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(SO))
				OutTargets.Add(MeshSO);
		}
		if (OutTargets.Num() > 0) return;

		for (UGSSceneObject* SO : Scene->GetAllObjectsRef()) {
			if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(SO))
				OutTargets.Add(MeshSO);
		}
	}
}

bool UGSAppExportMeshesToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	TArray<UDynamicMeshSO*> Targets;
	GatherExportTargets(Targets);
	return Targets.Num() > 0;
}

UInteractiveTool* UGSAppExportMeshesToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UGSAppExportMeshesTool* Tool = NewObject<UGSAppExportMeshesTool>(SceneState.ToolManager);
	Tool->SetTargetWorld(SceneState.World);

	TArray<UDynamicMeshSO*> Targets;
	GatherExportTargets(Targets);
	Tool->SetTargetMeshes(Targets);

	return Tool;
}


void UGSAppExportMeshesTool::SetTargetMeshes(const TArray<UDynamicMeshSO*>& Meshes)
{
	TargetMeshes.Reset();
	for (UDynamicMeshSO* SO : Meshes) {
		if (SO != nullptr) TargetMeshes.Add(SO);
	}
}


void UGSAppExportMeshesTool::Setup()
{
	UInteractiveTool::Setup();

	Settings = NewObject<UGSAppExportMeshesToolProperties>(this);
	Settings->RestoreProperties(this);
	AddToolPropertySource(Settings);
	Settings->WatchProperty(Settings->Format, [this](EGSAppExportMeshesToolFormat NewFormat) {
		UpdateVisibleSettingsForFormat();
		// glTF defines a right-handed, Y-up coordinate system with meters as the canonical
		// unit. An Unreal (LHS, Z-up, centimeters) mesh needs both axis-flips and a unit
		// conversion on the way out. Apply on transition into GLB; user can override
		// afterwards. Matches the import tool's default-reset behavior.
		if (NewFormat == EGSAppExportMeshesToolFormat::GLB) {
			Settings->UpTransform = EExportMeshToolUpMode::ZUpToYUp;
			Settings->HandedTransform = EExportMeshHandedMode::LHStoRHS;
			Settings->Units = EExportMeshDestUnits::Meters;
		}
	});
	Settings->NumTargetObjects = TargetMeshes.Num();

	OBJSettings = NewObject<UGSAppExportMeshesSettings_OBJFormat>(this);
	OBJSettings->RestoreProperties(this);
	AddToolPropertySource(OBJSettings);
	SetToolPropertySourceEnabled(OBJSettings, false);

	GLBSettings = NewObject<UGSAppExportMeshesSettings_GLBFormat>(this);
	GLBSettings->RestoreProperties(this);
	AddToolPropertySource(GLBSettings);
	SetToolPropertySourceEnabled(GLBSettings, false);

	ToolActions = NewObject<UGSAppExportMeshesToolActions>(this);
	ToolActions->ParentTool = this;
	AddToolPropertySource(ToolActions);

	ExportButtonsTarget = MakeShared<FGSActionButtonTarget>();
	ExportButtonsTarget->ExecuteCommand = [this](FString CommandName) { OnExportButtonClicked(CommandName); };
	ToolActions->ExportButtons.Target = ExportButtonsTarget;

	ToolActions->ExportButtons.SetUIPreset_LargeSize();
	ToolActions->ExportButtons.ButtonSpacingHorz = 4.0;
	ToolActions->ExportButtons.AddAction("ExportToFolder",
		LOCTEXT("ExportToFolder", "Export To Folder"),
		LOCTEXT("ExportToFolderTooltip", "Export the meshes to a folder, with filenames based on Actor/Component names"));
	ToolActions->ExportButtons.AddAction("ExportToFile",
		LOCTEXT("ExportToFile", "Export To File"),
		LOCTEXT("ExportToFileTooltip", "Export the meshes to a specific Filename. Multiple meshes will automatically be combined if necessary"));

	PresetButtonsTarget = MakeShared<FGSActionButtonTarget>();
	PresetButtonsTarget->ExecuteCommand = [this](FString CommandName) { OnPresetButtonClicked(CommandName); };
	Settings->TransformPresets.Target = PresetButtonsTarget;

	Settings->TransformPresets.SetUIPreset_DetailsSize();
	Settings->TransformPresets.ButtonSpacingHorz = 2.0; Settings->TransformPresets.ButtonSpacingVert = 1.0;
	Settings->TransformPresets.AddAction("Maya",
		LOCTEXT("MayaPreset", "Maya/Houdini"),
		LOCTEXT("MayaPresetTooltip", "Configure for Maya, Houdini, Marmoset, Substance, Godot, Roblox, Minecraft (RHS/YUp)"));
	Settings->TransformPresets.AddAction("Max",
		LOCTEXT("MaxPreset", "Max/Blender"),
		LOCTEXT("MaxPresetTooltip", "Configure for Max, Blender, Sketchup (RHS/ZUp)"));
	Settings->TransformPresets.AddAction("ZBrush",
		LOCTEXT("ZBrushPreset", "ZBrush"),
		LOCTEXT("ZBrushPresetTooltip", "Configure for ZBrush, Unity, C4D, Lightwave (LHS/ZUp)"));


	SetToolDisplayName(LOCTEXT("ToolName", "Export Meshes"));

	if (TargetMeshes.Num() == 0) {
		GetToolManager()->PostActiveToolShutdownRequest(this, EToolShutdownType::Cancel, true,
			LOCTEXT("NoTargets", "No Target Meshes"));
		return;
	}

	GetToolManager()->DisplayMessage(
		LOCTEXT("OnStartTool", "Export Meshes (use the Export button in the settings panel)"),
		EToolMessageLevel::UserNotification);

	UpdateVisibleSettingsForFormat();

	if (UGSToolSubsystem* Subsystem = UGSToolSubsystem::Get())
		Subsystem->EnableToolFeedbackWidget(this);
}

void UGSAppExportMeshesTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings) Settings->SaveProperties(this);
	if (OBJSettings) OBJSettings->SaveProperties(this);
	if (GLBSettings) GLBSettings->SaveProperties(this);

	if (UGSToolSubsystem* Subsystem = UGSToolSubsystem::Get())
		Subsystem->DisableToolFeedbackWidget(this);
}


void UGSAppExportMeshesTool::UpdateVisibleSettingsForFormat()
{
	SetToolPropertySourceEnabled(OBJSettings, false);
	SetToolPropertySourceEnabled(GLBSettings, false);

	if (Settings->Format == EGSAppExportMeshesToolFormat::OBJ)
	{
		SetToolPropertySourceEnabled(OBJSettings, true);
	}
	else if (Settings->Format == EGSAppExportMeshesToolFormat::GLB)
	{
		SetToolPropertySourceEnabled(GLBSettings, true);
	}
}


void UGSAppExportMeshesTool::OnExportButtonClicked(FString CommandName)
{
	if (CommandName == TEXT("ExportToFolder")) {
		ExecuteExport_Folder();
	}
	else if (CommandName == TEXT("ExportToFile")) {
		ExecuteExport_File();
	}
}
void UGSAppExportMeshesTool::OnPresetButtonClicked(FString CommandName)
{
	if (CommandName == TEXT("Maya")) {
		ConfigurePreset(EExportPreset::Maya);
	}
	else if (CommandName == TEXT("Max")) {
		ConfigurePreset(EExportPreset::Max);
	}
	else if (CommandName == TEXT("ZBrush")) {
		ConfigurePreset(EExportPreset::ZBrush);
	}
}


void UGSAppExportMeshesTool::ConfigurePreset(EExportPreset Preset)
{
	if (Preset == EExportPreset::Maya)
	{
		Settings->UpTransform = EExportMeshToolUpMode::ZUpToYUp;
		Settings->HandedTransform = EExportMeshHandedMode::LHStoRHS;
	}
	else if (Preset == EExportPreset::Max)
	{
		Settings->UpTransform = EExportMeshToolUpMode::Unmodified;
		Settings->HandedTransform = EExportMeshHandedMode::LHStoRHS;
	}
	else if (Preset == EExportPreset::ZBrush)
	{
		Settings->UpTransform = EExportMeshToolUpMode::ZUpToYUp;
		Settings->HandedTransform = EExportMeshHandedMode::Unmodified;
	}
}


void UGSAppExportMeshesTool::ExecuteExport_Folder()
{
	FString LastExportFolder = UGSPersistentUEToolSettings::GetLastMeshExportFolder();
	GS::GSErrorSet Errors;

	if (Settings->bSelectFolderOnExport)
	{
		bool bFolderSelected = false;
		FString FolderName;
		bFolderSelected = UGSPlatformSubsystem::GetPlatformAPI().ShowModalSelectFolderDialog(
			TEXT("Select Output Folder..."),
			LastExportFolder,
			FolderName
		);

		if (!bFolderSelected) return;

		LastExportFolder = FolderName;
	}
	else
	{
		FString OutputFolder = Settings->PathStruct.Path;
		if (FPaths::DirectoryExists(OutputFolder) == false)
		{
			UE_LOG(LogTemp, Error, TEXT("GSAppExportMeshesTool:: Tried to export to path %s which does not exist"), *OutputFolder);
			GetToolManager()->DisplayMessage(
				FText::Format(LOCTEXT("InvalidOutputFolderError", "Folder {0} does not exist"), FText::FromString(OutputFolder) ),
				EToolMessageLevel::UserError);
			return;
		}

		LastExportFolder = OutputFolder;
	}

	FPaths::NormalizeDirectoryName(LastExportFolder);
	FString BaseExportPath = LastExportFolder;
	if (TargetMeshes.Num() > 1 && Settings->bCombineInputs)
	{
		ExecuteExport_Combined(BaseExportPath, nullptr, Errors);
	}
	else
	{
		ExecuteExport_MultiFile(BaseExportPath, Errors);
	}

	UGSPersistentUEToolSettings::SetLastMeshExportFolder(LastExportFolder);
	if (UGSToolSubsystem* Subsystem = UGSToolSubsystem::Get())
		Subsystem->SetToolFeedbackStrings(Errors.SortByLevel());
}




void UGSAppExportMeshesTool::ExecuteExport_File()
{
	FString LastExportFolder = UGSPersistentUEToolSettings::GetLastMeshExportFolder();
	GS::GSErrorSet Errors;

	FString DefaultFilename = TEXT("mesh") + GetFormatExtension();
	FString MeshFilterType = GetFormatFileFilter();
	FString FileTypeFilter = MeshFilterType;

	FString SaveFilename;
	bool bFileSelected = UGSPlatformSubsystem::GetPlatformAPI().ShowModalSaveFileDialog(
		TEXT("Select Output File..."),
		LastExportFolder,
		DefaultFilename,
		MeshFilterType,
		SaveFilename
	);
	if (!bFileSelected)
		return;

	FPaths::NormalizeDirectoryName(SaveFilename);
	LastExportFolder = FPaths::GetPath(SaveFilename);

	ExecuteExport_Combined(LastExportFolder, &SaveFilename, Errors);

	UGSPersistentUEToolSettings::SetLastMeshExportFolder(LastExportFolder);
	if (UGSToolSubsystem* Subsystem = UGSToolSubsystem::Get())
		Subsystem->SetToolFeedbackStrings(Errors.SortByLevel());
}


static void ApplyMeshTransforms(FDynamicMesh3& Mesh, bool bFlipHandedness, bool bConvertToYUp,
	EExportMeshDestUnits UnitsConversion, double UniformScale)
{
	if (bFlipHandedness)
	{
		MeshTransforms::ApplyTransform(Mesh,
			[](FVector3d V) { return FVector3d(-V.X, V.Y, V.Z); },
			[](FVector3f N) { return FVector3f(-N.X, N.Y, N.Z); });
	}

	if (bConvertToYUp)
	{
		FTransformSRT3d Rotation = FTransformSRT3d::Identity();
		Rotation.SetRotation(FQuaterniond(FVector3d::UnitX(), -90.0, true));
		MeshTransforms::ApplyTransform(Mesh, Rotation);
	}


	if (UnitsConversion != EExportMeshDestUnits::Centimeters)
	{
		double UnitsScale = 1.0;
		switch (UnitsConversion) {
			case EExportMeshDestUnits::Meters: UnitsScale = 1.0/100.0; break;
			case EExportMeshDestUnits::Millimeters: UnitsScale = 1.0/0.1; break;
			case EExportMeshDestUnits::Inches: UnitsScale = 1.0/2.54; break;
			case EExportMeshDestUnits::Feet: UnitsScale = 1.0/30.48; break;
		}
		UniformScale *= UnitsScale;
	}

	if ( FMathd::Abs(UniformScale-1.0) > FMathd::ZeroTolerance )
		MeshTransforms::Scale(Mesh, FVector3d::One()*UniformScale, FVector3d::Zero());
}


namespace
{
	GSMeshExportUtils::EExportImageFormat ToExportImageFormat(EGSGLBImageType UIType)
	{
		return (UIType == EGSGLBImageType::JPEG)
			? GSMeshExportUtils::EExportImageFormat::JPEG
			: GSMeshExportUtils::EExportImageFormat::PNG;
	}

	// Convenience wrapper around the MeshExportUtils two-stage API: build the
	// in-memory glTF scene, then serialize it as a self-contained .glb file.
	bool ExportMeshToGLB(
		const FDynamicMesh3& Mesh,
		const UGSMaterialSet* MaterialSet,
		bool bIncludeMaterials,
		EGSGLBImageType ImageType,
		const FString& OutPath,
		GS::GSErrorSet& Errors)
	{
		GSMeshExportUtils::FMeshToGLTFOptions Opts;
		Opts.bIncludeMaterials = bIncludeMaterials;
		Opts.ImageFormat = ToExportImageFormat(ImageType);

		GSMeshExportUtils::FGLTFScene Scene;
		if (!GSMeshExportUtils::ConvertMeshToGLTFScene(Mesh, MaterialSet, Opts, Scene, Errors))
			return false;
		return GSMeshExportUtils::WriteGLTFSceneToGLB(Scene, OutPath);
	}
}




static void ConvertMeshToPolyMesh(const FDynamicMesh3& SourceMesh,
	EGSExportMeshesToolTopologyMode TopologyMode, int GroupLayer,
	GS::PolyMesh& PolyMeshOut, GS::GSErrorSet& ErrorsOut)
{
	if ( TopologyMode == EGSExportMeshesToolTopologyMode::GroupsAsPolygons )
		GS::ConvertDynamicMeshGroupsToPolyMesh(SourceMesh, GroupLayer, PolyMeshOut, &ErrorsOut);
	else
		GS::ConvertDynamicMeshToPolyMesh(SourceMesh, PolyMeshOut);

	if (ErrorsOut.ContainsErrorOfType(EGSStandardErrors::InvalidTopology_DegenerateFace)
		|| ErrorsOut.ContainsErrorOfType(EGSStandardErrors::InvalidTopology_MultipleGroupBoundaries))
	{
		ErrorsOut.AppendError(0, GS::EGSErrorLevel::Warning, "Some faces in the source mesh may be modified or missing in the output");
	}
}



void UGSAppExportMeshesTool::ExecuteExport_Combined(const FString& OutputBaseFolder, FString* UseFilePath, GS::GSErrorSet& Errors)
{
	bool bTransformToWorldSpace = (Settings->bWorldSpace || TargetMeshes.Num() > 1);

	FDynamicMesh3 CombinedMesh;
	int NumValid = 0;
	for (int32 k = 0; k < TargetMeshes.Num(); ++k)
	{
		UDynamicMeshSO* TargetSO = TargetMeshes[k];
		if (TargetSO == nullptr) continue;
		AActor* TargetActor = TargetSO->GetActor();
		UPrimitiveComponent* TargetComponent = TargetSO->GetMeshComponent();
		if (TargetActor == nullptr || TargetComponent == nullptr)
			continue;

		FTransform SourceTransform = TargetActor->GetActorTransform();

		FDynamicMesh3 SourceMesh = TargetSO->GetMeshCopy();

		if (bTransformToWorldSpace)
		{
			MeshTransforms::ApplyTransform(SourceMesh, (FTransformSRT3d)SourceTransform, true);
		}

		if (CombinedMesh.TriangleCount() == 0)
		{
			CombinedMesh = MoveTemp(SourceMesh);
		}
		else
		{
			FDynamicMeshEditor Editor(&CombinedMesh);
			FMeshIndexMappings Tmp;
			Editor.AppendMesh(&SourceMesh, Tmp);
		}
		NumValid++;
	}

	FString OutputPath;
	if (UseFilePath != nullptr)
	{
		OutputPath = *UseFilePath;
	}
	else
	{
		FString FileName(Settings->BaseName);
		if (FileName.IsEmpty())
			FileName = TEXT("CombinedMesh");
		OutputPath = FPaths::Combine(OutputBaseFolder, FileName + GetFormatExtension());
	}

	EGSExportMeshesToolTopologyMode TopologyMode = EGSExportMeshesToolTopologyMode::Triangles;
	if (Settings->Format == EGSAppExportMeshesToolFormat::OBJ)
		TopologyMode = OBJSettings->Faces;

	ApplyMeshTransforms(CombinedMesh,
		Settings->HandedTransform == EExportMeshHandedMode::LHStoRHS,
		Settings->UpTransform == EExportMeshToolUpMode::ZUpToYUp,
		Settings->Units, Settings->Scale);

	bool bWriteOK = false;

	if (Settings->Format == EGSAppExportMeshesToolFormat::GLB)
	{
		// Materials can only travel through the Combined path when exactly one source
		// SO contributes — multi-mesh combine would need MaterialID remapping that the
		// current AppendMesh path doesn't preserve cleanly.
		const UGSMaterialSet* MatSet = nullptr;
		if (GLBSettings->bMaterials && NumValid == 1) {
			for (UDynamicMeshSO* SO : TargetMeshes) {
				if (SO != nullptr) { MatSet = SO->GetMaterialSet(); break; }
			}
		}
		else if (GLBSettings->bMaterials && NumValid > 1) {
			Errors.AppendError(0, EGSErrorLevel::Warning,
				"GLB material export is skipped when multiple meshes are combined into a single file");
		}
		bWriteOK = ExportMeshToGLB(CombinedMesh, MatSet, GLBSettings->bMaterials,
			GLBSettings->ImageType, OutputPath, Errors);
	}
	else
	{
		// TODO: polymesh construction is perhaps not the most efficient for large meshes...
		//bool bWritePolyMesh = (TopologyMode == EGSExportMeshesToolTopologyMode::GroupsAsPolygons) ||
		//	(CombinedMesh.TriangleCount() < 50000);
		bool bWritePolyMesh = true;
		if (bWritePolyMesh)
		{
			GS::PolyMesh PolyMesh;
			ConvertMeshToPolyMesh(CombinedMesh, TopologyMode, 0, PolyMesh, Errors);
			bWriteOK = WritePolyMeshToPath(PolyMesh, OutputPath, Errors);
		}
		else {
			GS::DenseMesh DenseMesh;
			GS::ConvertDynamicMeshToDenseMesh(CombinedMesh, DenseMesh);
			bWriteOK = WriteDenseMeshToPath(DenseMesh, OutputPath, Errors);
		}
	}

	if (!bWriteOK)
	{
		Errors.AppendError(0, EGSErrorLevel::Error, TCHAR_TO_UTF8(*FString::Printf(TEXT("Failed to write Mesh to Path %s"), *OutputPath)));
	}
	else
	{
		GetToolManager()->DisplayMessage(
			FText::Format(LOCTEXT("CombinedFileExportMessage", "Exported {0} meshes to {0}"), NumValid, FText::FromString(OutputPath)),
			EToolMessageLevel::UserNotification);
	}
}


void UGSAppExportMeshesTool::ExecuteExport_MultiFile(const FString& OutputBaseFolder, GS::GSErrorSet& Errors)
{
	TArray<FString> FilePaths;
	FilePaths.SetNum(TargetMeshes.Num());
	for (int32 k = 0; k < TargetMeshes.Num(); ++k)
	{
		UDynamicMeshSO* TargetSO = TargetMeshes[k];
		if (TargetSO == nullptr) continue;
		AActor* TargetActor = TargetSO->GetActor();
		UPrimitiveComponent* TargetComponent = TargetSO->GetMeshComponent();
		if (TargetActor == nullptr || TargetComponent == nullptr)
			continue;

		FString FileName(Settings->BaseName);
		if (Settings->bNameFromActor)
		{
			FileName = (Settings->bAddComponentName) ?
				FString::Printf(TEXT("%s_%s"), *TargetActor->GetActorNameOrLabel(), *TargetComponent->GetName())
				: FString::Printf(TEXT("%s"), *TargetActor->GetActorNameOrLabel());
		}
		if (FileName.IsEmpty())
			FileName = TEXT("Mesh");
		FString OutputPath = FPaths::Combine(OutputBaseFolder, FileName + GetFormatExtension());

		if (FilePaths.Contains(OutputPath))
		{
			// todo: could check file existence here too
			int Counter = 0;
			while (FilePaths.Contains(OutputPath))
			{
				Counter++;
				FString UniqueSuffix = FString::Printf(TEXT("_%d%s"), Counter, *GetFormatExtension());
				OutputPath = FPaths::Combine(OutputBaseFolder, FileName + UniqueSuffix);
			}
		}
		FilePaths[k] = OutputPath;
	}


	int NumValid = 0;
	for (int32 k = 0; k < TargetMeshes.Num(); ++k)
	{
		UDynamicMeshSO* TargetSO = TargetMeshes[k];
		if (TargetSO == nullptr) continue;
		AActor* TargetActor = TargetSO->GetActor();
		UPrimitiveComponent* TargetComponent = TargetSO->GetMeshComponent();
		if (TargetActor == nullptr || TargetComponent == nullptr)
			continue;

		FString OutputPath = FilePaths[k];

		FTransform SourceTransform = TargetActor->GetActorTransform();

		FDynamicMesh3 SourceMesh = TargetSO->GetMeshCopy();

		if (Settings->bWorldSpace)
		{
			MeshTransforms::ApplyTransform(SourceMesh, (FTransformSRT3d)SourceTransform, true);
		}

		ApplyMeshTransforms(SourceMesh,
			Settings->HandedTransform == EExportMeshHandedMode::LHStoRHS,
			Settings->UpTransform == EExportMeshToolUpMode::ZUpToYUp,
			Settings->Units, Settings->Scale);

		EGSExportMeshesToolTopologyMode TopologyMode = EGSExportMeshesToolTopologyMode::Triangles;
		if (Settings->Format == EGSAppExportMeshesToolFormat::OBJ)
			TopologyMode = OBJSettings->Faces;

		bool bThisWriteOK = false;
		if (Settings->Format == EGSAppExportMeshesToolFormat::GLB)
		{
			const UGSMaterialSet* MatSet = GLBSettings->bMaterials ? TargetSO->GetMaterialSet() : nullptr;
			bThisWriteOK = ExportMeshToGLB(SourceMesh, MatSet, GLBSettings->bMaterials,
				GLBSettings->ImageType, OutputPath, Errors);
		}
		else
		{
			GS::PolyMesh PolyMesh;
			ConvertMeshToPolyMesh(SourceMesh, TopologyMode, 0, PolyMesh, Errors);
			bThisWriteOK = WritePolyMeshToPath(PolyMesh, OutputPath, Errors);
		}

		if (!bThisWriteOK) {
			Errors.AppendError(0, EGSErrorLevel::Error, TCHAR_TO_UTF8(*FString::Printf(TEXT("Failed to write Actor %s Component %s to Path %s"),
					*TargetActor->GetActorNameOrLabel(), *TargetComponent->GetName(), *OutputPath)));
		}
		else
			NumValid++;
	}

	if (NumValid > 0) {
		if (TargetMeshes.Num() == 1)
		{
			GetToolManager()->DisplayMessage(
				FText::Format(LOCTEXT("SingleFileExportMessage", "Exported mesh to {0}"), FText::FromString(FilePaths[0])),
				EToolMessageLevel::UserNotification);
		}
		else
		{
			GetToolManager()->DisplayMessage(
				FText::Format(LOCTEXT("MultiFileExportMessage", "Exported {0} meshes"), NumValid),
				EToolMessageLevel::UserNotification);
		}
	}
}




bool UGSAppExportMeshesTool::WritePolyMeshToPath(GS::PolyMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors)
{
	bool bWriteOK = false;
	switch (Settings->Format)
	{
	case EGSAppExportMeshesToolFormat::STL:
		bWriteOK = WriteMeshToPath_STL(Mesh, FilePath, Errors); break;
	case EGSAppExportMeshesToolFormat::OBJ:
	default:
		bWriteOK = WriteMeshToPath_OBJ(Mesh, FilePath, Errors); break;
	}
	return bWriteOK;
}

bool UGSAppExportMeshesTool::WriteMeshToPath_STL(GS::PolyMesh& Mesh, const FString& FilePath, GS::GSErrorSet & Errors)
{
	Errors.AppendError("STL format not yet supported");
	return false;
}

bool UGSAppExportMeshesTool::WriteMeshToPath_OBJ(GS::PolyMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors)
{
	GS::OBJFormatData OBJData;
	GS::PolyMeshToOBJFormatData(Mesh, OBJData);

	GS::OBJWriter::WriteOptions OBJOptions;
	OBJOptions.bVertexColors = OBJSettings->bVertexColors;
	OBJOptions.bNormals = OBJSettings->bNormals;
	OBJOptions.bUVs = OBJSettings->bUVs;

	std::string StdStringPath(TCHAR_TO_UTF8(*FilePath));
	GS::FileTextWriter Writer = GS::FileTextWriter::OpenFile(StdStringPath);
	if (!Writer)
		return false;
	bool bWriteOK = GS::OBJWriter::WriteOBJ(Writer, OBJData, OBJOptions);
	Writer.CloseFile();
	return bWriteOK;
}




bool UGSAppExportMeshesTool::WriteDenseMeshToPath(GS::DenseMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors)
{
	bool bWriteOK = false;
	switch (Settings->Format)
	{
	case EGSAppExportMeshesToolFormat::STL:
		bWriteOK = WriteMeshToPath_STL(Mesh, FilePath, Errors); break;
	case EGSAppExportMeshesToolFormat::OBJ:
	default:
		bWriteOK = WriteMeshToPath_OBJ(Mesh, FilePath, Errors); break;
	}
	return bWriteOK;
}

bool UGSAppExportMeshesTool::WriteMeshToPath_STL(GS::DenseMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors)
{
	Errors.AppendError("STL format not yet supported");
	return false;
}

bool UGSAppExportMeshesTool::WriteMeshToPath_OBJ(GS::DenseMesh& Mesh, const FString& FilePath, GS::GSErrorSet& Errors)
{
	GS::OBJFormatData OBJData;
	GS::DenseMeshToOBJFormatData(Mesh, OBJData);

	GS::OBJWriter::WriteOptions OBJOptions;
	OBJOptions.bVertexColors = OBJSettings->bVertexColors;
	OBJOptions.bNormals = OBJSettings->bNormals;
	OBJOptions.bUVs = OBJSettings->bUVs;

	std::string StdStringPath(TCHAR_TO_UTF8(*FilePath));
	GS::FileTextWriter Writer = GS::FileTextWriter::OpenFile(StdStringPath);
	if (!Writer)
		return false;
	bool bWriteOK = GS::OBJWriter::WriteOBJ(Writer, OBJData, OBJOptions);
	Writer.CloseFile();
	return bWriteOK;
}



const FString& UGSAppExportMeshesTool::GetFormatExtension() const
{
	static const FString Extension_STL(TEXT(".stl"));
	static const FString Extension_OBJ(TEXT(".obj"));
	static const FString Extension_GLB(TEXT(".glb"));

	switch (Settings->Format)
	{
	case EGSAppExportMeshesToolFormat::STL: return Extension_STL;
	case EGSAppExportMeshesToolFormat::GLB: return Extension_GLB;
	default:
	case EGSAppExportMeshesToolFormat::OBJ: return Extension_OBJ;
	}
}

const FString& UGSAppExportMeshesTool::GetFormatFileFilter() const
{
	static const FString Filter_STL(TEXT("STL File (*.stl)|*.stl"));
	static const FString Filter_OBJ(TEXT("OBJ File (*.obj)|*.obj"));
	static const FString Filter_GLB(TEXT("GLB File (*.glb)|*.glb"));

	switch (Settings->Format)
	{
	case EGSAppExportMeshesToolFormat::STL: return Filter_STL;
	case EGSAppExportMeshesToolFormat::GLB: return Filter_GLB;
	default:
	case EGSAppExportMeshesToolFormat::OBJ: return Filter_OBJ;
	}
}



#undef LOCTEXT_NAMESPACE
