#include "CotangentAppCoreModule.h"
#include "UObject/CoreRedirects.h"

#define LOCTEXT_NAMESPACE "FCotangentAppCoreModule"

void FCotangentAppCoreModule::StartupModule()
{
}

void FCotangentAppCoreModule::ShutdownModule()
{
	// This function may be called during shutdown to clean up your module.  For modules that support dynamic reloading,
	// we call this function before unloading the module.
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FCotangentAppCoreModule, CotangentAppCore)