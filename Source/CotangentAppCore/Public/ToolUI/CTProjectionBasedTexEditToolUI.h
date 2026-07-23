#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "CTProjectionBasedTexEditToolUI.generated.h"

class UCTWeightsDownloadDialog;


UCLASS()
class COTANGENTAPPCORE_API UCTProjectionBasedTexEditToolUI : public UGSInteractiveToolUI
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
	//! Centered floating popup that appears while StableDiffusion weights are downloading.
	//! Created lazily in InitializeUI; OnCancel wired to UStableDiffusionCppSubsystem::
	//! CancelInFlightDownload so clicking Cancel unwinds the in-flight RequestImgEdit with
	//! bSuccess=false.
	UPROPERTY()
	TObjectPtr<UCTWeightsDownloadDialog> DownloadDialog;
};
