#include "MeshmixerAPIModule.h"
#include "Interfaces/IPluginManager.h"

#define LOCTEXT_NAMESPACE "FMeshmixerAPIModule"

void FMeshmixerAPIModule::StartupModule()
{
}

void FMeshmixerAPIModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FMeshmixerAPIModule, MeshmixerAPI)