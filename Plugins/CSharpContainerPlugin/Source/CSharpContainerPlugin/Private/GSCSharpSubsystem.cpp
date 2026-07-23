// Copyright Gradientspace Corp. All Rights Reserved.
#include "GSCSharpSubsystem.h"
#include "CSharpContainerPlugin.h"
#include "Misc/CoreDelegates.h"

#include "init_csharp.h"
#include "MeshOps/MeshOpsInternal.h"

#include "MeshOps/AutoRepairMesh.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Generators/SphereGenerator.h"

UGSCSharpSubsystem::UGSCSharpSubsystem()
{
}

void UGSCSharpSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{

}
void UGSCSharpSubsystem::Deinitialize()
{
}


bool UGSCSharpSubsystem::IsTickable() const
{
	return true;
}
void UGSCSharpSubsystem::Tick(float DeltaTime)
{
}


TStatId UGSCSharpSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UGSCSharpSubsystem, STATGROUP_Tickables);
}


bool UGSCSharpSubsystem::IsInitialized() const
{
	return HostContext.IsValid();
}

bool UGSCSharpSubsystem::InitializeHostContext(FString PluginBinariesPath)
{
	// load nethost dll

	FString NetHostLibraryPath;
#if PLATFORM_WINDOWS
	NetHostLibraryPath = FPaths::Combine(PluginBinariesPath, TEXT("nethost.dll"));
#elif PLATFORM_MAC
	NetHostLibraryPath = FPaths::Combine(*BaseDir, TEXT("Source/ThirdParty/CSharpContainerPluginLibrary/Mac/Release/nethost.dylib"));
#elif PLATFORM_LINUX
	NetHostLibraryPath = FPaths::Combine(*BaseDir, TEXT("Binaries/ThirdParty/CSharpContainerPluginLibrary/Linux/x86_64-unknown-linux-gnu/nethost.so"));
#endif // PLATFORM_WINDOWS

	// force nethost library to load...but we don't actually need the handle?
	check(NetHostLibraryPath.IsEmpty() == false);
	void* NetHostDLLHandle = FPlatformProcess::GetDllHandle(*NetHostLibraryPath);
	if (NetHostDLLHandle == nullptr)
		return false;


	HostContext = MakePimpl<GS::CSharpHostContext>();

	FString root_path = FPaths::ConvertRelativePathToFull(PluginBinariesPath) + TEXT("/");
	GS::string_t base_path(TCHAR_TO_WCHAR(*root_path));

	GS::string_t runtimeconfig_filename = TCHAR_TO_WCHAR( TEXT("GSToolCoreSharp.runtimeconfig.json") );

	bool bOK = GS::initialize_csharp_context(base_path, runtimeconfig_filename, *HostContext);
	if (!bOK)
		HostContext.Reset();

	return bOK;
}

bool UGSCSharpSubsystem::InitializeBindings()
{
	if (!ensure(HostContext.IsValid()))
		return false;

	GSI::MeshOpFunctions::InitializeFunctions(*HostContext);

	// InitializeFunctions() resolves each C# entry point to a function pointer and leaves it
	// null if the assembly/method couldn't be found. A null binding means the C# side did not
	// load correctly, so treat it as an initialization failure rather than crashing later when
	// the tool tries to invoke through a null pointer.
	return GSI::MeshOpFunctions::AutoRepairMesh != nullptr;
}



bool UGSCSharpSubsystem::LazyInitialize()
{
	UGSCSharpSubsystem* CSSubsystem = GEngine->GetEngineSubsystem<UGSCSharpSubsystem>();;
	if (!ensure(CSSubsystem))
		return false;

	// A prior attempt already failed. Don't retry a known-bad load, and don't re-broadcast the
	// failure (which would re-open the error dialog on every subsequent C# call this session).
	// Checked before IsInitialized() because a bindings failure leaves HostContext valid (so
	// IsInitialized() would report true) even though the C# functions never resolved.
	if (CSSubsystem->bInitializeFailed)
		return false;

	// Already up and running - nothing to do.
	if (CSSubsystem->IsInitialized())
		return true;

	FString CSharpBinariesPath = FCSharpContainerPluginModule::GetCSharpBinariesPath();

	if (!CSSubsystem->InitializeHostContext(CSharpBinariesPath))
	{
		const FString Message = FString::Printf(
			TEXT("Cotangent could not start its C# runtime (host context failed to load).\n\n")
			TEXT("Features that rely on C# (such as Mesh AutoRepair) are unavailable.\n\n")
			TEXT("Try installing the .NET 8 Runtime and restart the app (see the Cotangent website for details)\n\n")
		);
		CSSubsystem->bInitializeFailed = true;
		CSSubsystem->InitializeFailedDelegate.Broadcast(Message);
		return false;
	}

	if (!CSSubsystem->InitializeBindings())
	{
		const FString Message = FString::Printf(
			TEXT("Cotangent started its C# runtime but could not bind the required functions.\n\n")
			TEXT("Features that rely on C# (such as Mesh AutoRepair) are unavailable.\n\n")
			TEXT("Try installing the .NET 8 Runtime and restart the app (see the Cotangent website for details)\n\n")
		);
		CSSubsystem->bInitializeFailed = true;
		CSSubsystem->InitializeFailedDelegate.Broadcast(Message);
		return false;
	}

	return true;

	// test...
	//UE::Geometry::FSphereGenerator SphereGen;
	//SphereGen.NumPhi = 8;
	//SphereGen.NumTheta = 8;
	//UE::Geometry::FDynamicMesh3 InputMesh(&SphereGen.Generate());
	//InputMesh.RemoveTriangle(0);
	//UE::Geometry::FDynamicMesh3 OutputMesh;
	//bool bOK = GS::AutoRepairMesh(InputMesh, OutputMesh, GS::AutoRepairMeshOptions());
	//ensure(bOK);
}



