#pragma once

#include "UObject/Object.h"
#include "WidgetModel/GSUITypes.h"
#include <memory>

#include "GSToolSettingsPanel.generated.h"

namespace GS { class WidgetScene; class Widget; class ControlPanel; }
class UInteractiveTool;
class UGSInteractiveToolUI;

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSToolSettingsPanel : public UObject
{
	GENERATED_BODY()
public:
	void Initialize();

	virtual void OnBeginTool(UInteractiveTool* Tool);
	virtual void OnEndTool();
	
	virtual void UpdateWidgetScene(GS::WidgetScene& Scene);

protected:
	std::shared_ptr<GS::ControlPanel> SettingsPanel;
	bool bSceneUpdatePending = false;

	UPROPERTY()
	TWeakObjectPtr<UInteractiveTool> ActiveTool = nullptr;

	UPROPERTY()
	TObjectPtr<UGSInteractiveToolUI> ActiveToolUI = nullptr;

	struct FToolWidget {
		std::shared_ptr<GS::Widget> Widget;
		GS::TopLevelWidgetConfig TLConfig;
	};
	TArray<FToolWidget> ActiveToolWidgets;
	TArray<FToolWidget> PendingRemoveWidgets;
};