// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "CTFeatureEraserToolUI.generated.h"

class UCTWeightsDownloadDialog;


UCLASS()
class COTANGENTAPPCORE_API UCTFeatureEraserToolUI : public UGSInteractiveToolUI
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
	//! Centered floating popup shown while StableDiffusion inpaint weights are downloading.
	//! Created lazily in InitializeUI; Cancel wired to CancelInFlightDownload.
	UPROPERTY()
	TObjectPtr<UCTWeightsDownloadDialog> DownloadDialog;
};
