// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIWidgetScene.h"

using namespace GS;

void WidgetScene::ClearWidgets()
{
	Scene.clear();
}

TopLevelWidgetPtr WidgetScene::FindOrAddWidget(WidgetPtr addWidget, const TopLevelWidgetConfig& TLConfig)
{
	for (TopLevelWidgetInfo& info : Scene) {
		if (info.TopLevelWidget->Widget.get() == addWidget.get())
			return info.TopLevelWidget;
	}
	TopLevelWidgetInfo newInfo;
	newInfo.TopLevelWidget = std::make_shared<TopLevelWidget>();
	newInfo.TopLevelWidget->Widget = addWidget;
	newInfo.TopLevelWidget->Config = TLConfig;
	Scene.push_back(newInfo);
	return newInfo.TopLevelWidget;
}

bool WidgetScene::RemoveWidget(WidgetPtr removeWidget)
{
	int N = (int)Scene.size();
	for ( auto itr = Scene.begin(); itr != Scene.end(); itr++)
	{
		if (itr->TopLevelWidget->Widget.get() == removeWidget.get())
		{
			Scene.erase(itr);
			return true;
		}
	}
	return false;
}