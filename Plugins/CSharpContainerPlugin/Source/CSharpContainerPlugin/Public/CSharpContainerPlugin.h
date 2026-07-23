// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "Modules/ModuleManager.h"

class FCSharpContainerPluginModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static FString GetCSharpBinariesPath();

private:
	/** Handle to the test dll we will load */
	void*	ExampleLibraryHandle;

	static FString CSharpBinariesPath;
	void OnPostEngineInit();
};
