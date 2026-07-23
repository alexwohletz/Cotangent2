// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "FrameworkUI/GSInteractiveToolUI.h"

#include "CTHoleFillToolUI.generated.h"


UCLASS()
class COTANGENTAPPCORE_API UCTHoleFillToolUI : public UGSInteractiveToolUI
{
	GENERATED_BODY()
public:
	virtual UClass* GetSupportedToolClass() const override;

	virtual void InitializeUI(
		UInteractiveTool* BaseTool,
		std::shared_ptr<GS::ControlPanel> settingsPanel) override;
};
