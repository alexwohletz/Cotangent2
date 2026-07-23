// Copyright Gradientspace Corp. All Rights Reserved.

#include "ONNXProcessingCpp.h"

#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogONNXProcessingCpp, Log, All);

#define LOCTEXT_NAMESPACE "FONNXProcessingCppModule"

FONNXProcessingCppModule& FONNXProcessingCppModule::Get()
{
	return FModuleManager::LoadModuleChecked<FONNXProcessingCppModule>(TEXT("ONNXProcessingCpp"));
}

void FONNXProcessingCppModule::StartupModule()
{
	UE_LOG(LogONNXProcessingCpp, Log, TEXT("ONNXProcessingCpp module loaded"));
}

void FONNXProcessingCppModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FONNXProcessingCppModule, ONNXProcessingCpp)
