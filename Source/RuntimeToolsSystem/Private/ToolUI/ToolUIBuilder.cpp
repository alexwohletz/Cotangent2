#include "ToolUI/ToolUIBuilder.h"


std::shared_ptr<GS::SimpleMenuSource> GS::BuildDefaultToolSettingsMenu(
	std::function<void()>&& ResetToDefaultsFunc
)
{
	std::shared_ptr<GS::SimpleMenuSource> Menu = std::make_shared<GS::SimpleMenuSource>();
	GS::SimpleMenuItem ResetToDefaults;
	ResetToDefaults.Label = "Reset to Defaults";
	ResetToDefaults.Action = std::move(ResetToDefaultsFunc);
	Menu->AddItem(std::move(ResetToDefaults));

	return Menu;
}