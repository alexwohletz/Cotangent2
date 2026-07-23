#include "GSBaseGameInstance.h"

// for UI hack
#include "Kismet/GameplayStatics.h"
#include "GameFramework/GameUserSettings.h"

void UGSGameInstance::Init()
{
    Super::Init();


	// this is still too late to pre-empt the window being shown at a smaller size first...

	bool bDoCameraSetup = true;
#if WITH_EDITOR
	if (GEditor && (GEditor->PlayWorld != nullptr))		// detect PIE
		bDoCameraSetup = false;
#endif

	// camera setup
	if (bDoCameraSetup)
	{
		UGameUserSettings* gameSettings = GEngine->GetGameUserSettings();
		if (gameSettings->GetFullscreenMode() != EWindowMode::Windowed) {

			gameSettings->SetFullscreenMode(EWindowMode::Windowed);

			TArray<FIntPoint> Resolutions;
			UKismetSystemLibrary::GetConvenientWindowedResolutions(Resolutions);
			if (Resolutions.Num() > 0) {
				int UseResolutionIdx = FMath::Max(0, Resolutions.Num() - 2);
				FIntPoint SetResolution = Resolutions[UseResolutionIdx];
				gameSettings->SetScreenResolution(SetResolution);
			}
			gameSettings->ConfirmVideoMode();

		}
		else
		{
			// in windowed mode, we will restore last user-confirmed resolution
			FIntPoint LastResolution = gameSettings->GetLastConfirmedScreenResolution();
			gameSettings->SetScreenResolution(LastResolution);
		}

		gameSettings->ApplySettings(true);
		gameSettings->SaveSettings();
	}
}