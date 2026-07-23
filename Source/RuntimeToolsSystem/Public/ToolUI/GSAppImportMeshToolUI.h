#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "GSAppImportMeshToolUI.generated.h"


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSAppImportMeshToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual UClass* GetSupportedToolClass() const override;

	virtual void InitializeUI(
		UInteractiveTool* BaseTool,
		std::shared_ptr<GS::ControlPanel> settingsPanel) override;
};
