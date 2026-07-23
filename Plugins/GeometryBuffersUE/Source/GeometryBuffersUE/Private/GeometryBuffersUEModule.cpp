#include "GeometryBuffersUEModule.h"

#include "Interfaces/IPluginManager.h"

#define LOCTEXT_NAMESPACE "FGeometryBuffersUEModule"

void FGeometryBuffersUEModule::StartupModule()
{
	// This code will execute after your module is loaded into memory; the exact timing is specified in the .uplugin file per-module

	FString BaseDir = IPluginManager::Get().FindPlugin("GeometryBuffersUE")->GetBaseDir();
#if WITH_EDITOR
	FString DLLPath = FPaths::Combine(BaseDir, "ThirdParty/geometrybuffers/lib/Debug/geometrybuffers.dll");
#else
	FString DLLPath = FPaths::Combine(BaseDir, "ThirdParty/geometrybuffers/lib/Release/geometrybuffers.dll");
#endif
	GeometryBuffersDLLHandle = FPlatformProcess::GetDllHandle(*DLLPath);

}

void FGeometryBuffersUEModule::ShutdownModule()
{
	// This function may be called during shutdown to clean up your module.  For modules that support dynamic reloading,
	// we call this function before unloading the module.

	if (GeometryBuffersDLLHandle != nullptr)
		FPlatformProcess::FreeDllHandle(GeometryBuffersDLLHandle);
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FGeometryBuffersUEModule, GeometryBuffersUE)