// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

/**
 * ONNX inference module. The native ONNX Runtime DLL is loaded by UE's
 * NNERuntimeORT plugin; this module owns nothing but the subsystem and
 * weights downloader. Inference itself lives on UONNXProcessingCppSubsystem.
 */
class ONNXPROCESSINGCPP_API FONNXProcessingCppModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static FONNXProcessingCppModule& Get();
};
