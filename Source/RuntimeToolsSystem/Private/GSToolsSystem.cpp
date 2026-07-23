#include "GSToolsSystem.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "RuntimeToolsFramework/ToolsContextActor.h"
#include "Components/DynamicMeshComponent.h"
#include "PreviewMesh.h"
#include "CoreGlobals.h"

namespace local
{
	static int ChangeDepth = 0;

	static float CurrentDPIScale = 1.0;

	struct FRenderInfoProviderEntry
	{
		int32 Handle = 0;
		GS::FRenderInfoProvider Provider;
	};
	static TArray<FRenderInfoProviderEntry> RenderInfoProviders;
	static int32 NextRenderInfoProviderHandle = 1;
}

void GS::BeginChanges(const FText& Description)
{
	local::ChangeDepth++;
	URuntimeToolsFrameworkSubsystem::Get()->GetTransactionsAPI()->BeginUndoTransaction(Description);
}

void GS::AddChange(UObject* TargetObject, TUniquePtr<FToolCommandChange> Change, const FText& Description, bool bIsSceneModificationChange)
{
	ensure(local::ChangeDepth != 0);
	bool bEndChange = false;
	if ( local::ChangeDepth == 0 ) {
		GS::BeginChanges(Description);
		bEndChange = true;
	}

	URuntimeToolsFrameworkSubsystem::Get()->AppendChange(TargetObject, MoveTemp(Change), Description, bIsSceneModificationChange);

	if (bEndChange) {
		GS::EndChanges();
	}
}

void GS::EndChanges()
{
	URuntimeToolsFrameworkSubsystem::Get()->GetTransactionsAPI()->EndUndoTransaction();
	local::ChangeDepth--;
}


UWorld* GS::GetToolsWorld()
{
	URuntimeToolsFrameworkSubsystem* Subsystem = URuntimeToolsFrameworkSubsystem::Get();
	return Subsystem ? Subsystem->TargetWorld : nullptr;
}



void GS::ConfigureDMCForToolSystem(UDynamicMeshComponent* DMComponent, 
	bool bEnableFlatShading, bool bEnableGroupColors)
{
#ifdef USING_GSENGINE
	DMComponent->SetEnableBarycentricUVChannel(true, 1);

	// disable automatic switching to a VertexColor material for Polygroup/VertexColor color override modes.
	// We will use our own materials for this (maybe cotangent-specific?)
	DMComponent->SetEnableColorOverrideModeMaterial(false);
#endif

	if (bEnableFlatShading)
		DMComponent->SetEnableFlatShading(true);
	if (bEnableGroupColors)
		DMComponent->SetColorOverrideMode(EDynamicMeshComponentColorOverrideMode::Polygroups);
}

void GS::ConfigurePreviewMeshForToolSystem(UPreviewMesh* PreviewMesh, 
	bool bDefaultMaterials, bool bEnableFlatShading, bool bEnableGroupColors)
{
	if (UDynamicMeshComponent* DMC = Cast< UDynamicMeshComponent>(PreviewMesh->GetRootComponent())) {
		ConfigureDMCForToolSystem(DMC, bEnableFlatShading, bEnableGroupColors);
	} else 
		ensure(false);
	if (bDefaultMaterials)
		PreviewMesh->SetMaterials({ GetDefaultMeshMaterial() });
}

UMaterialInterface* GS::GetDefaultMeshMaterial()
{
	return UGSSceneSubsystem::Get()->SelectedMaterial;
}


void GS::BeginFocusCamera()
{
	URuntimeToolsFrameworkSubsystem::Get()->ContextActor->OnFocus();
}

void GS::SetCurrentDPIScale(float Scale)
{
	if (Scale != local::CurrentDPIScale)
	{
		UE_LOG(LogTemp, Warning, TEXT("Setting DPI scale to %f"), Scale);
		local::CurrentDPIScale = Scale;
	}
}

float GS::GetCurrentDPIScale()
{
	return local::CurrentDPIScale;
}


void GS::RegisterEndOfFrameSceneAction(TFunction<void(void)>&& Func)
{
	UGSSceneSubsystem::Get()->RegisterEndOfFrameSceneAction(MoveTemp(Func));
}

bool GS::IsAppShuttingDown()
{
	return IsEngineExitRequested();
}


int32 GS::RegisterRenderInfoProvider(FRenderInfoProvider Provider)
{
	if (!Provider)
		return 0;
	const int32 Handle = local::NextRenderInfoProviderHandle++;
	local::RenderInfoProviders.Add(local::FRenderInfoProviderEntry{ Handle, MoveTemp(Provider) });
	return Handle;
}

void GS::UnregisterRenderInfoProvider(int32 ProviderHandle)
{
	if (ProviderHandle == 0)
		return;
	local::RenderInfoProviders.RemoveAll([ProviderHandle](const local::FRenderInfoProviderEntry& Entry)
	{
		return Entry.Handle == ProviderHandle;
	});
}

void GS::GatherRenderInfoLines(TArray<FString>& OutLines)
{
	for (const local::FRenderInfoProviderEntry& Entry : local::RenderInfoProviders)
	{
		if (Entry.Provider)
			Entry.Provider(OutLines);
	}
}