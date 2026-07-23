#pragma once

#include "GameFramework/GameUserSettings.h"

#include "ModelGridAppUserSettings.generated.h"

UCLASS()
class GSMODELGRIDAPP_API UModelGridAppUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

	UModelGridAppUserSettings();

public:

	/** Camera FOV */
	UPROPERTY(config)
	int FieldOfView = 45;

protected:



public:
	// override APIs
	virtual void ApplyNonResolutionSettings() override;
};