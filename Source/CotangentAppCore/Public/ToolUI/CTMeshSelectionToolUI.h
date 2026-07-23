#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "CTMeshSelectionToolUI.generated.h"

class UCTMeshSelectionTool;


UCLASS()
class COTANGENTAPPCORE_API UCTMeshSelectionToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual UClass* GetSupportedToolClass() const override;

	virtual void InitializeUI(
		UInteractiveTool* BaseTool,
		std::shared_ptr<GS::ControlPanel> settingsPanel) override;
};