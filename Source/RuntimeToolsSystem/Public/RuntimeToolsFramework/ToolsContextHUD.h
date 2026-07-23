#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "ToolsContextHUD.generated.h"

UCLASS()
class RUNTIMETOOLSSYSTEM_API AToolsContextHUD : public AHUD
{
    GENERATED_BODY()

public:
    virtual void DrawHUD() override;
};
