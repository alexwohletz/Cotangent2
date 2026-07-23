#include "ToolsFrameworkDemoGameModeBase.h"
#include "Engine/GameInstance.h"

#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "RuntimeToolsFramework/GSHotkeySubsystem.h"
#include "FrameworkUI/GSToolUISubsystem.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "CotangentAppSubsystem.h"

#include "RuntimeToolsFramework/GSToolManager.h"

#include "DrawAndRevolveTool.h"
#include "MeshVertexSculptTool.h"

#include "Tools/GSPlaneCutTool.h"
#include "Tools/GSAddPrimitiveTool.h"
#include "Tools/GSDrawPolygonTool.h"
#include "Tools/GSDynamicMeshSculptTool.h"
#include "Tools/GSRemeshMeshTool.h"
#include "Tools/GSMeshBooleanTool.h"
#include "Tools/GSPolyEditTool.h"
#include "Tools/GSMakeSolidTool.h"
#include "Tools/GSTriSelectTool.h"
#include "Tools/GSMeshAutoRepairTool.h"

#include "Tools/RuntimeModelGridEditorTool.h"
#include "Tools/RuntimeCreateModelGridTool.h"

#include "Tools/GSAppImportMeshTool.h"
#include "Tools/ExportMeshTool.h"
#include "Tools/GSAppExportMeshTool.h"

#include "Tools/CTMeshSelectionTool.h"
#include "Tools/CTMeasureTool.h"
#include "Tools/CTSectionTool.h"
#include "Tools/CTFeatureEraserTool.h"
#include "Tools/CTMeshSegmentTool.h"
#include "Tools/CTMeshLabelTool.h"
#include "Tools/CTWeldEdgesTool.h"
#include "Tools/CTHoleFillTool.h"
#include "Tools/CTCombineMeshesTool.h"
#include "Tools/CTDuplicateMeshesTool.h"
#include "Tools/CTSplitMeshesTool.h"
#include "Tools/CTCompareMeshesTool.h"
#include "Tools/CTRuntimePixelPaintTool.h"
#include "Tools/CTRuntimeTexturePaintTool.h"
#include "Tools/CTLiveStampTool.h"
#include "Tools/CTStampBasedEditTool.h"
#include "Tools/CTProjectionBasedTexEditTool.h"
#include "Tools/CTAutoUVTool.h"
#include "Tools/CTTextureUtilityTool.h"
#include "Tools/CTMaterialUtilityTool.h"

#include "Kismet/GameplayStatics.h"

// for UI hack
#include "GameFramework/GameUserSettings.h"


//AToolsFrameworkDemoGameModeBase::AToolsFrameworkDemoGameModeBase()
//{
//	PrimaryActorTick.bStartWithTickEnabled = true;
//	PrimaryActorTick.bCanEverTick = true;
//}

AToolsFrameworkDemoGameModeBase::AToolsFrameworkDemoGameModeBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.bCanEverTick = true;
}


void AToolsFrameworkDemoGameModeBase::PostInitProperties()
{
	Super::PostInitProperties();
}


void AToolsFrameworkDemoGameModeBase::StartPlay()
{
	Super::StartPlay();

	// todo need access to UModelGridAppUserSettings here but it is in different module...
	APlayerCameraManager* CameraManager = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	CameraManager->SetFOV(45.0f);

	UKismetSystemLibrary::ExecuteConsoleCommand(GetWorld(), "t.MaxFPS 60", nullptr);

	InitializeToolsSystem();
}


void AToolsFrameworkDemoGameModeBase::EndPlay(const EEndPlayReason::Type Reason)
{
	ShutdownToolsSystem();

	Super::EndPlay(Reason);


	// save user settings on shutdown, to save any user-set resolution
	UGameUserSettings* gameSettings = GEngine->GetGameUserSettings();
	if (gameSettings->GetFullscreenMode() != EWindowMode::Windowed)
		gameSettings->SetFullscreenMode(EWindowMode::Windowed);
	gameSettings->SaveSettings();
}


void AToolsFrameworkDemoGameModeBase::InitializeToolsSystem()
{
	UWorld* World = GetWorld();
	UGameInstance* GameInstance = GetGameInstance();
	check(World && GameInstance);

	// enable cheats so debug console commands (e.g. viewmode) work in non-editor builds
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0))
	{
		PC->EnableCheats();
	}

	// create Hotkey subsystem
	UGSHotkeySubsystem::InitializeSingleton( UGameInstance::GetSubsystem<UGSHotkeySubsystem>(GameInstance) );

	// create Scene subsystem
	SceneSystem = UGameInstance::GetSubsystem<UGSSceneSubsystem>(GameInstance);
	UGSSceneSubsystem::InitializeSingleton(SceneSystem);

	// create Tools subsystem
	ToolsSystem = UGameInstance::GetSubsystem<URuntimeToolsFrameworkSubsystem>(GameInstance);
	URuntimeToolsFrameworkSubsystem::InitializeSingleton(ToolsSystem);

	// create ToolUI subsystem
	ToolUISystem = UGameInstance::GetSubsystem<UGSToolUISubsystem>(GameInstance);
	UGSToolUISubsystem::InitializeSingleton(ToolUISystem);

	CotangentSystem = UGameInstance::GetSubsystem<UCotangentAppSubsystem>(GameInstance);
	UCotangentAppSubsystem::InitializeSingleton(CotangentSystem);

	check(SceneSystem && ToolsSystem && ToolUISystem && CotangentSystem);

	// initialize Tools and Scene systems
	ToolsSystem->InitializeToolsContext(World);
	SceneSystem->InitializeToolsContext(World, ToolsSystem->GetTransactionsAPI());

	RegisterTools();

	ToolUISystem->InitializeStandardUIElements();
	ToolUISystem->InitializeImGui(World);
	ToolUISystem->UpdateToolPalette();
	ToolUISystem->AutoRegisterToolUIs();

	CotangentSystem->Setup(World);

	ToolUISystem->OnAppInitializationComplete();

	// initialize w/ empty scene
	SceneSystem->NewScene(true);
}


void AToolsFrameworkDemoGameModeBase::RegisterTools()
{
	UGSToolManager* ToolManager = ToolsSystem->GetToolManager();

	auto ImportMeshToolBuilder = NewObject<UGSAppImportMeshToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UGSAppImportMeshTool>(), "Import Mesh", ImportMeshToolBuilder, EGSToolType::Model | EGSToolType::Texture, -1000);

	auto AddPrimitiveToolBuilder = NewObject<UGSAddBoxPrimitiveToolBuilder>();
	AddPrimitiveToolBuilder->ShapeType = UAddPrimitiveToolBuilder::EMakeMeshShapeType::Box;
	ToolManager->RegisterToolTypeExt( GetDefault<UGSAddBoxPrimitiveTool>(), "Add Box", AddPrimitiveToolBuilder, EGSToolType::Model, -20);

	auto CTDuplicateMeshesToolBuilder = NewObject<UCTDuplicateMeshesToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTDuplicateMeshesTool>(), "Duplicate", CTDuplicateMeshesToolBuilder, EGSToolType::Model, 30);

	auto CTCombineMeshesToolBuilder = NewObject<UCTCombineMeshesToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTCombineMeshesTool>(), "Combine", CTCombineMeshesToolBuilder, EGSToolType::Model, 31);

	auto CTSplitMeshesToolBuilder = NewObject<UCTSplitMeshesToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTSplitMeshesTool>(), "Split", CTSplitMeshesToolBuilder, EGSToolType::Model, 32);

	auto CTMeshSelectionToolBuilder = NewObject<UCTMeshSelectionToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTMeshSelectionTool>(), "Select", CTMeshSelectionToolBuilder, EGSToolType::Model | EGSToolType::Texture, 60);

	auto CTMeshSegmentToolBuilder = NewObject<UCTMeshSegmentToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTMeshSegmentTool>(), "AI Select", CTMeshSegmentToolBuilder, EGSToolType::Model | EGSToolType::Texture, 61);


		auto DynaSculptToolBuilder = NewObject<UGSDynamicMeshSculptToolBuilder>();
	DynaSculptToolBuilder->bEnableRemeshing = true;
	ToolManager->RegisterToolTypeExt(GetDefault<UGSDynamicMeshSculptTool>(), "Sculpt", DynaSculptToolBuilder, EGSToolType::Model, 170);

	//auto DrawPolygonToolBuilder = NewObject<UGSDrawPolygonToolBuilder>();
	//ToolManager->RegisterToolTypeExt(GetDefault<UGSDrawPolygonTool>(), "DrawPolygon", DrawPolygonToolBuilder);

	//auto PolyRevolveToolBuilder = NewObject<UDrawAndRevolveToolBuilder>();
	//ToolManager->RegisterToolTypeExt(GetDefault<UDrawAndRevolveTool>(), "PolyRevolve", PolyRevolveToolBuilder);

	//auto PolyEditToolBuilder = NewObject<UGSePolyEditToolBuilder>();
	//ToolManager->RegisterToolTypeExt(GetDefault<UGSPolyEditTool>(), "EditPolygons", PolyEditToolBuilder);

	auto PlaneCutToolBuilder = NewObject<UGSPlaneCutToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UGSPlaneCutTool>(), "Plane Cut", PlaneCutToolBuilder, EGSToolType::Model, 180);

	auto MeshBooleanToolBuilder = NewObject<UGSMeshBooleanToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UGSMeshBooleanTool>(), "Boolean", MeshBooleanToolBuilder, EGSToolType::Model, 181);

	auto RemeshMeshToolBuilder = NewObject<UGSRemeshMeshToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UGSRemeshMeshTool>(), "Remesh", RemeshMeshToolBuilder, EGSToolType::Model, 190);

	//auto VertexSculptToolBuilder = NewObject<UMeshVertexSculptToolBuilder>();
	//ToolManager->RegisterToolTypeExt(GetDefault<UMeshVertexSculptTool>(), "VertexSculpt", VertexSculptToolBuilder);

	auto MakeSolidToolBuilder = NewObject<UGSMakeSolidToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UGSMakeSolidTool>(), "Make Solid", MakeSolidToolBuilder, EGSToolType::Model, 200);

	auto CTWeldEdgesToolBuilder = NewObject<UCTWeldEdgesToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTWeldEdgesTool>(), "Weld", CTWeldEdgesToolBuilder, EGSToolType::Model, 210);

	auto CTHoleFillToolBuilder = NewObject<UCTHoleFillToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTHoleFillTool>(), "Fill Holes", CTHoleFillToolBuilder, EGSToolType::Model, 215);

	auto MeshAutoRepairToolBuilder = NewObject<UGSMeshAutoRepairToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UGSMeshAutoRepairTool>(), "AutoRepair", MeshAutoRepairToolBuilder, EGSToolType::Model, 220);


	auto CTMeasureToolBuilder = NewObject<UCTMeasureToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTMeasureTool>(), "Measure", CTMeasureToolBuilder, EGSToolType::Model, 300);

	auto CTSectionToolBuilder = NewObject<UCTSectionToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTSectionTool>(), "Section", CTSectionToolBuilder, EGSToolType::Model, 301);

	auto CTCompareToolBuilder = NewObject<UCTCompareMeshesToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTCompareMeshesTool>(), "Compare", CTCompareToolBuilder, EGSToolType::Model, 302);

	auto CTMeshLabelToolBuilder = NewObject<UCTMeshLabelToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTMeshLabelTool>(), "Label", CTMeshLabelToolBuilder, EGSToolType::Model, 303);

	//auto CreateModelGridToolBuilder = NewObject<URuntimeCreateModelGridToolBuilder>();
	//ToolManager->RegisterToolTypeExt(GetDefault<URuntimeCreateModelGridTool>(), "CreateModelGrid", CreateModelGridToolBuilder);

	////auto ModelGridEditorToolBuilder = NewObject<UModelGridEditorToolBuilder>();
	//auto ModelGridEditorToolBuilder = NewObject<UGSModelGridEditorToolBuilder>();
	//ToolManager->RegisterToolTypeExt(GetDefault<UModelGridEditorTool>(), "EditModelGrid", ModelGridEditorToolBuilder);

	auto ExportMeshToolBuilder = NewObject<UGSAppExportMeshesToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UGSAppExportMeshesTool>(), "ExportMesh", ExportMeshToolBuilder, EGSToolType::Model | EGSToolType::Texture, 1000);



	// texture tools

	auto CTAutoUVToolBuilder = NewObject<UCTAutoUVToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTAutoUVTool>(), "Auto UV", CTAutoUVToolBuilder, EGSToolType::Texture, 100);

	auto CTTextureUtilityToolBuilder = NewObject<UCTTextureUtilityToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTTextureUtilityTool>(), "Tex Util", CTTextureUtilityToolBuilder, EGSToolType::Texture, 105);

	auto CTMaterialUtilityToolBuilder = NewObject<UCTMaterialUtilityToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTMaterialUtilityTool>(), "Mat Util", CTMaterialUtilityToolBuilder, EGSToolType::Texture, 106);

	auto CTRuntimePixelPaintToolBuilder = NewObject<UCTRuntimePixelPaintToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTRuntimePixelPaintTool>(), "Pixel Paint", CTRuntimePixelPaintToolBuilder, EGSToolType::Texture, 200);

	auto CTRuntimeTexturePaintToolBuilder = NewObject<UCTRuntimeTexturePaintToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTRuntimeTexturePaintTool>(), "Texture Paint", CTRuntimeTexturePaintToolBuilder, EGSToolType::Texture, 201);

	auto CTLiveStampToolBuilder = NewObject<UCTLiveStampToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTLiveStampTool>(), "Live Stamp", CTLiveStampToolBuilder, EGSToolType::Texture, 300);

	auto CTStampBasedEditToolBuilder = NewObject<UCTStampBasedEditToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTStampBasedEditTool>(), "AI Stamp Edit", CTStampBasedEditToolBuilder, EGSToolType::Texture, 301);

	auto CTProjectionBasedTexEditToolBuilder = NewObject<UCTProjectionBasedTexEditToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTProjectionBasedTexEditTool>(), "AI Project Edit", CTProjectionBasedTexEditToolBuilder, EGSToolType::Texture, 302);

	auto CTFeatureEraserToolBuilder = NewObject<UCTFeatureEraserToolBuilder>();
	ToolManager->RegisterToolTypeExt(GetDefault<UCTFeatureEraserTool>(), "Feature Eraser", CTFeatureEraserToolBuilder, EGSToolType::Texture, 320);


}


void AToolsFrameworkDemoGameModeBase::ShutdownToolsSystem()
{
	if (ToolsSystem && ToolsSystem->HaveActiveTool())
	{
		ToolsSystem->CancelOrCompleteActiveTool(true);
	}
}


void AToolsFrameworkDemoGameModeBase::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (ToolsSystem)
	{
		ToolsSystem->Tick(DeltaTime);
		ToolUISystem->UpdateOnTick();
	}

	if (CotangentSystem)
	{
		CotangentSystem->Tick(DeltaTime);
	}
}



