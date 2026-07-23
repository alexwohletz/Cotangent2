#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class FBoostPolygonModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
