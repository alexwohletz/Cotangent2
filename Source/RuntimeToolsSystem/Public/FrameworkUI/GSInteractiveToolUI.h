#pragma once

#include "UObject/Object.h"
#include "WidgetModel/GSUITypes.h"
#include <memory>

#include "GSInteractiveToolUI.generated.h"

class UInteractiveTool;
namespace GS { class WidgetScene; class Widget;  class ControlPanel; }


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSInteractiveToolUI : public UObject
{
	GENERATED_BODY()
public:

	virtual UClass* GetSupportedToolClass() const { return nullptr; }

	//! implement in subclass
	virtual void InitializeUI(UInteractiveTool* Tool, std::shared_ptr<GS::ControlPanel> settingsPanel)
	{
		check(false); // must be implemented in subclass
	}

	// this is called after Initialize() to find any new top-level widgets that the ToolUI may have created
	// (eg extra toolbars/etc)
	virtual void EnumerateAdditionalTopLevelWidgets(
		TFunctionRef<void(std::shared_ptr<GS::Widget>, const GS::TopLevelWidgetConfig&)> AddWidgetFunc) {}



protected:
	void Initialize(std::shared_ptr<GS::ControlPanel> settingsPanel)
	{
		SettingsPanel = settingsPanel;
	}

	std::shared_ptr<GS::ControlPanel> SettingsPanel;
};

