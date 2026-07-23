#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "CTMaterialUtilityToolUI.generated.h"


UCLASS()
class COTANGENTAPPCORE_API UCTMaterialUtilityToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual UClass* GetSupportedToolClass() const override;

	virtual void InitializeUI(
		UInteractiveTool* BaseTool,
		std::shared_ptr<GS::ControlPanel> settingsPanel) override;
};
