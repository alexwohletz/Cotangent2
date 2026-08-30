#include "Tools/GSDynamicMeshSculptTool.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"

#include "ToolBuilderUtil.h"
#include "Tools/GSToolUtils.h"


#define LOCTEXT_NAMESPACE "UGSDynamicMeshSculptTool"

UMeshSurfacePointTool* UGSDynamicMeshSculptToolBuilder::CreateNewTool(const FToolBuilderState& SceneState) const
{
	UGSDynamicMeshSculptTool* SculptTool = NewObject<UGSDynamicMeshSculptTool>(SceneState.ToolManager);
	SculptTool->SetEnableRemeshing(this->bEnableRemeshing);
	SculptTool->SetWorld(SceneState.World);
	return SculptTool;
}



void UGSDynamicMeshSculptTool::Setup()
{
	UDynamicMeshSculptTool::Setup();

	// UDynamicMeshSculptTool::CalculateBrushRadius() is private in stock UE 5.5, so a subclass
	// can't call it (nor replicate it - it assigns the private CurrentBrushRadius). The public
	// virtual OnPropertyModified() wraps it and does nothing else, so route through that; it
	// ignores both arguments. Works against stock and the GSUnrealEngine fork alike.
	BrushProperties->WatchProperty(BrushProperties->BrushSize.AdaptiveSize,
		[&](float) { OnPropertyModified(BrushProperties, nullptr); });

	ExtendedSettings = NewObject<UGSDynamicMeshSculptToolExtendedSettings>();
	AddToolPropertySource(ExtendedSettings);
	ExtendedSettings->RestoreProperties(this);

	SculptProperties->bDetailPreservingSmooth = !ExtendedSettings->bEnableRemeshInSmoothing;
	RemeshProperties->TriangleSize = FMath::Clamp(-ExtendedSettings->RemeshTargetSize, -5, 5);

	ExtendedSettings->WatchProperty(ExtendedSettings->bEnableRemeshInSmoothing, [&](bool bNewValue) {
		SculptProperties->bDetailPreservingSmooth = !ExtendedSettings->bEnableRemeshInSmoothing;
	});
	ExtendedSettings->WatchProperty(ExtendedSettings->RemeshTargetSize, [&](int NewValue) {
		RemeshProperties->TriangleSize = FMath::Clamp(-ExtendedSettings->RemeshTargetSize, -5, 5);
	});

	// hardcoded settings for CT
	SculptProperties->bPreserveUVFlow = false;


	// TODO: add right-clutch mechanic
}

void UGSDynamicMeshSculptTool::Shutdown(EToolShutdownType ShutdownType)
{
	ExtendedSettings->SaveProperties(this);
	UDynamicMeshSculptTool::Shutdown(ShutdownType);
}


void UGSDynamicMeshSculptTool::ResetToDefaults()
{
	auto CurBrushType = SculptProperties->PrimaryBrushType;

	static TSet<FString> SkipSculptProps = { "bFreezeTarget" };

	GS::ResetToDefaults(BrushProperties);
	GS::ResetToDefaults(SculptProperties, &SkipSculptProps);
	GS::ResetToDefaults(RemeshProperties);
	GS::ResetToDefaults(ExtendedSettings);

	SculptProperties->PrimaryBrushType = CurBrushType;

	// hardcoded settings for CT
	SculptProperties->bPreserveUVFlow = false;
}


#undef LOCTEXT_NAMESPACE