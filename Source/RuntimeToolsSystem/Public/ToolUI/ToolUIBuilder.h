#pragma once

#include "HAL/Platform.h"
#include "WidgetModel/GSUISimpleMenuSource.h"
#include <memory>

namespace GS
{

RUNTIMETOOLSSYSTEM_API std::shared_ptr<GS::SimpleMenuSource> 
BuildDefaultToolSettingsMenu(
	std::function<void()>&& ResetToDefaultsFunc	
);


template<typename ToolType>
std::shared_ptr<GS::SimpleMenuSource> BuildDefaultToolSettingsMenu(ToolType* Tool)
{
	return GS::BuildDefaultToolSettingsMenu(
		[Tool]() { Tool->ResetToDefaults(); }
	);
}


}