#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "CTMeshSegmentToolUI.generated.h"

class UCTWeightsDownloadDialog;


UCLASS()
class COTANGENTAPPCORE_API UCTMeshSegmentToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual UClass* GetSupportedToolClass() const override;

	virtual void InitializeUI(
		UInteractiveTool* BaseTool,
		std::shared_ptr<GS::ControlPanel> settingsPanel) override;

	virtual void EnumerateAdditionalTopLevelWidgets(
		TFunctionRef<void(std::shared_ptr<GS::Widget>, const GS::TopLevelWidgetConfig&)> AddWidgetFunc) override;

protected:
	//! Centered floating popup that appears while SAM3 weights are downloading. Created
	//! lazily in InitializeUI; OnCancel wired to USam3CppSubsystem::CancelInFlightDownload
	//! so clicking Cancel unwinds the in-flight Segment/BeginSession via bSuccess=false.
	UPROPERTY()
	TObjectPtr<UCTWeightsDownloadDialog> DownloadDialog;
};
