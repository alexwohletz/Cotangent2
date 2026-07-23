#pragma once

#include "UObject/Object.h"
#include "WidgetModel/GSUICustomWidget.h"

#include "GSSceneBrowser.generated.h"

namespace GS { class Widget; }
namespace GS { class ControlPanel; }
class UGSSceneSubsystem;
class UGSSceneObject;
class GSSceneTreeWidget;
typedef std::shared_ptr<GSSceneTreeWidget> GSSceneTreeWidgetPtr;

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSSceneBrowser : public UObject
{
	GENERATED_BODY()
public:
	void Initialize();
	void Update();

	std::shared_ptr<GS::Widget> GetWidget() const;

protected:
	std::shared_ptr<GS::ControlPanel> ControlPanel;
	GSSceneTreeWidgetPtr SceneTreeWidget;

	void OnSceneModified(UGSSceneSubsystem* SceneSystem);
};


class GSSceneTreeWidget : public GS::CustomWidget
{
public:
	static constexpr int32_t CustomWidgetType = 0x7373;
	
	GSSceneTreeWidget() : CustomWidget(CustomWidgetType) 
	{
	}

	virtual void DrawImmediate(GS::EWidgetBackend backendType) override;

protected:
	TArray<UGSSceneObject*> PendingNewSelection;
	void ApplyPendingNewSelection();
};

