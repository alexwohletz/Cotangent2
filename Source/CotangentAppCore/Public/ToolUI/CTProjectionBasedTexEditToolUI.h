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
	//! Centered floating popup shown while the ONNX background-removal model downloads.
	//! Created lazily in InitializeUI and driven by UONNXProcessingCppSubsystem's weights
	//! download events. No Cancel: that subsystem exposes no abort entry point.
	UPROPERTY()
	TObjectPtr<UCTWeightsDownloadDialog> DownloadDialog;
};
