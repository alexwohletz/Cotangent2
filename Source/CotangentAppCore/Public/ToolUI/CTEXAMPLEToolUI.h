#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "CTEXAMPLEToolUI.generated.h"


UCLASS()
class COTANGENTAPPCORE_API UCTEXAMPLEToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual UClass* GetSupportedToolClass() const override;

	virtual void InitializeUI(
		UInteractiveTool* BaseTool,
		std::shared_ptr<GS::ControlPanel> settingsPanel) override;
};