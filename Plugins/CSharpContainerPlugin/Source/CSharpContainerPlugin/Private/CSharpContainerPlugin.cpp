// Copyright Gradientspace Corp. All Rights Reserved.

#include "CSharpContainerPlugin.h"
#include "Misc/MessageDialog.h"
#include "Modules/ModuleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "HAL/PlatformProcess.h"
#include "init_csharp.h"

#include "GSCSharpSubsystem.h"

#include "GeometryBuffersUEModule.h"

#define LOCTEXT_NAMESPACE "FCSharpContainerPluginModule"

FString FCSharpContainerPluginModule::CSharpBinariesPath = "C:\\";

FString FCSharpContainerPluginModule::GetCSharpBinariesPath()
{
	return CSharpBinariesPath;
}

void FCSharpContainerPluginModule::StartupModule()
{
	// not sure why we have to explicitly load this? for some reason dependencies are not working...
	// ((why are we loading it here at all?))
	FModuleManager::Get().LoadModuleChecked<FGeometryBuffersUEModule>("GeometryBuffersUE");

	// Get the base directory of this plugin
	FString BaseDir = IPluginManager::Get().FindPlugin("CSharpContainerPlugin")->GetBaseDir();

	// set up path to C# binaries (dlls)
#if PLATFORM_WINDOWS
	CSharpBinariesPath = FPaths::Combine(*BaseDir, TEXT("Binaries/ThirdParty/CSharpContainerPluginLibrary/Win64"));
#elif PLATFORM_MAC
    // todo
#elif PLATFORM_LINUX
	// todo
#endif // PLATFORM_WINDOWS

	// deferring this to subsytem now (similar to OnPostEngineInit code)

//	// load nethost dll
//
//	FString NetHostLibraryPath;
//#if PLATFORM_WINDOWS
//	NetHostLibraryPath = FPaths::Combine(*BinariesPath, TEXT("nethost.dll"));
//#elif PLATFORM_MAC
//	NetHostLibraryPath = FPaths::Combine(*BaseDir, TEXT("Source/ThirdParty/CSharpContainerPluginLibrary/Mac/Release/nethost.dylib"));
//#elif PLATFORM_LINUX
//	NetHostLibraryPath = FPaths::Combine(*BaseDir, TEXT("Binaries/ThirdParty/CSharpContainerPluginLibrary/Linux/x86_64-unknown-linux-gnu/nethost.so"));
//#endif // PLATFORM_WINDOWS
//
//	// force nethost library to load...but we don't actually need the handle?
//	check(NetHostLibraryPath.IsEmpty() == false);
//	FPlatformProcess::GetDllHandle(*NetHostLibraryPath);

	// add postinit where we will initialize C# bindings
	//FCoreDelegates::OnPostEngineInit.AddRaw(this, &FCSharpContainerPluginModule::OnPostEngineInit);
}


void FCSharpContainerPluginModule::OnPostEngineInit()
{
	// deferring this to actual usage of C#, to avoid taking down entire
	// app if there are issues (and also to avoid build problem)
	// See Subsystem header

	//if (UGSCSharpSubsystem* CSSubsystem = GEngine->GetEngineSubsystem<UGSCSharpSubsystem>())
	//{
	//	CSSubsystem->InitializeHostContext(CSharpBinariesPath);
	//	CSSubsystem->InitializeBindings();

	//	UE::Geometry::FSphereGenerator SphereGen;
	//	SphereGen.NumPhi = 8;
	//	SphereGen.NumTheta = 8;
	//	UE::Geometry::FDynamicMesh3 InputMesh(&SphereGen.Generate());
	//	InputMesh.RemoveTriangle(0);
	//	UE::Geometry::FDynamicMesh3 OutputMesh;
	//	bool bOK = GS::AutoRepairMesh(InputMesh, OutputMesh, GS::AutoRepairMeshOptions());
	//	ensure(bOK);
	//}
}


void FCSharpContainerPluginModule::ShutdownModule()
{
	// This function may be called during shutdown to clean up your module.  For modules that support dynamic reloading,
	// we call this function before unloading the module.

}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FCSharpContainerPluginModule, CSharpContainerPlugin)
