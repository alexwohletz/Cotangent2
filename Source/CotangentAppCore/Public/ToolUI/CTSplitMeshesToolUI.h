#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "CTSplitMeshesToolUI.generated.h"


UCLASS()
class COTANGENTAPPCORE_API UCTSplitMeshesToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual UClass* GetSupportedToolClass() const override;

	virtual void InitializeUI(
		UInteractiveTool* BaseTool,
		std::shared_ptr<GS::ControlPanel> settingsPanel) override;
};