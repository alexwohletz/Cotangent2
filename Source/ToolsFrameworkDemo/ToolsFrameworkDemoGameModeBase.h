#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ToolsFrameworkDemoGameModeBase.generated.h"

class URuntimeToolsFrameworkSubsystem;
class UGSToolUISubsystem;
class UGSSceneSubsystem;
class UCotangentAppSubsystem;

/**
 * AToolsFrameworkDemoGameModeBase is a GameMode that initializes the UGSSceneSubsystem and 
 * URuntimeToolsFrameworkSubsystem, and then registers various Tools (see InitializeToolsSystem).
 * 
 * The GameMode Tick also ticks the Tools system
 */
UCLASS()
class TOOLSFRAMEWORKDEMO_API AToolsFrameworkDemoGameModeBase : public AGameModeBase
{
	GENERATED_UCLASS_BODY()
	
public:
	//AToolsFrameworkDemoGameModeBase();

	virtual void Tick(float DeltaTime) override;
	virtual void StartPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	virtual void InitializeToolsSystem();
	virtual void ShutdownToolsSystem();

	virtual void RegisterTools();

	UPROPERTY()
	URuntimeToolsFrameworkSubsystem* ToolsSystem;

	UPROPERTY()
	UGSToolUISubsystem* ToolUISystem;

	UPROPERTY()
	UGSSceneSubsystem* SceneSystem;

	UPROPERTY()
	TObjectPtr<UCotangentAppSubsystem> CotangentSystem;
	


// debugging
	virtual void PostInitProperties() override;
};
