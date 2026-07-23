#include "RuntimeToolsSystemModule.h"
#include "UObject/CoreRedirects.h"

#define LOCTEXT_NAMESPACE "FRuntimeToolsSystemModule"

void FRuntimeToolsSystemModule::StartupModule()
{
	// This code will execute after your module is loaded into memory; the exact timing is specified in the .uplugin file per-module
	TArray<FCoreRedirect> Redirects;
	Redirects.Emplace(ECoreRedirectFlags::Type_Class, TEXT("/Script/RuntimeToolsSystem.RuntimeMeshSceneSubsystem"), TEXT("/Script/RuntimeToolsSystem.GSSceneSubsystem"));
	FCoreRedirects::AddRedirectList(Redirects, TEXT("RuntimeToolsModule"));
}

void FRuntimeToolsSystemModule::ShutdownModule()
{
	// This function may be called during shutdown to clean up your module.  For modules that support dynamic reloading,
	// we call this function before unloading the module.
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FRuntimeToolsSystemModule, RuntimeToolsSystem)