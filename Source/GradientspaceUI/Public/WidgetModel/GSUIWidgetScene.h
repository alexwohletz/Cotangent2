// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "GradientspaceUIPlatform.h"
#include "WidgetModel/GSUIWidget.h"
#include "WidgetModel/GSUITypes.h"
#include "Core/FunctionRef.h"

#include <vector>

namespace GS
{


// do we need this struct? could just return a handle and store the Config in the TopLevelWidgetInfo...
class GRADIENTSPACEUI_API TopLevelWidget
{
public:
	WidgetPtr Widget;
	TopLevelWidgetConfig Config;
};
typedef std::shared_ptr<TopLevelWidget> TopLevelWidgetPtr;


class GRADIENTSPACEUI_API WidgetScene
{
public:
	
	void ClearWidgets();
	
	TopLevelWidgetPtr FindOrAddWidget(WidgetPtr addWidget, const TopLevelWidgetConfig& TLConfig = TopLevelWidgetConfig());
	bool RemoveWidget(WidgetPtr removeWidget);

	void EnumerateTopLevelWidgets(FunctionRef<void(TopLevelWidgetPtr)> WidgetFunc) const
	{
		for (const TopLevelWidgetInfo& info : Scene)
			WidgetFunc(info.TopLevelWidget);
	}

protected:
	struct TopLevelWidgetInfo
	{
		TopLevelWidgetPtr TopLevelWidget;
	};

	std::vector<TopLevelWidgetInfo> Scene;
};


}