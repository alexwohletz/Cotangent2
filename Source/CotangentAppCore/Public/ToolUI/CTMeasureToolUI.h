#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "CTMeasureToolUI.generated.h"

class UCTMeasureTool;

UCLASS()
class COTANGENTAPPCORE_API UCTMeasureToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual UClass* GetSupportedToolClass() const override;

	virtual void InitializeUI(
		UInteractiveTool* BaseTool,
		std::shared_ptr<GS::ControlPanel> settingsPanel) override;

	void SaveCurrentMeasurementsToCSV();

	UPROPERTY()
	TWeakObjectPtr<UCTMeasureTool> ToolWeakPtr;
};