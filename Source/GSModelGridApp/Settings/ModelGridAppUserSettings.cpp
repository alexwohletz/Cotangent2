#include "ModelGridAppUserSettings.h"

UModelGridAppUserSettings::UModelGridAppUserSettings()
{
	ResolutionSizeX = 1024;
	ResolutionSizeY = 768;
}

void UModelGridAppUserSettings::ApplyNonResolutionSettings()
{
	UGameUserSettings::ApplyNonResolutionSettings();

	// set FOV somehow...
	//UE_LOG(LogTemp, Warning, TEXT("UModelGridAppUserSettings Setting FOV to..."));

}