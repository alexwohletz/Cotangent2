// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

/**
 * Runtime module shell for the FalAI subsystem. There's no native dependency to
 * load here — the subsystem talks to Fal.ai over HTTP via FHttpModule. This
 * module exists so the subsystem header has a STATELESS_MODULE_API export macro
 * and to give callers a single dependency name in their .Build.cs.
 */
class FALAI_API FFalAIModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
