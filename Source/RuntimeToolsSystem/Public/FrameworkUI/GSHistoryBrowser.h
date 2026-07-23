#pragma once

#include "UObject/Object.h"
#include "WidgetModel/GSUICustomWidget.h"

#include "GSHistoryBrowser.generated.h"

namespace GS { class Widget; }
namespace GS { class ControlPanel; }
class GSHistoryTreeWidget;
typedef std::shared_ptr<GSHistoryTreeWidget> GSHistoryTreeWidgetPtr;

/**
 * Top-level debug panel that visualizes the USceneHistoryManager undo/redo stack
 * as a tree: each FChangeHistoryTransaction is an expandable node, and expanding it
 * reveals its child FChangeHistoryRecord's (description, TargetObject, FCommandChange).
 * Opened from the Debug > History menu. Built like UGSSceneBrowser: a GS::ControlPanel
 * wrapping a GS::CustomWidget that draws directly with ImGui.
 */
UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSHistoryBrowser : public UObject
{
	GENERATED_BODY()
public:
	void Initialize();

	std::shared_ptr<GS::Widget> GetWidget() const;

protected:
	std::shared_ptr<GS::ControlPanel> ControlPanel;
	GSHistoryTreeWidgetPtr HistoryTreeWidget;
};


class GSHistoryTreeWidget : public GS::CustomWidget
{
public:
	static constexpr int32_t CustomWidgetType = 0x4854;  // 'HT' for History Tree

	GSHistoryTreeWidget() : CustomWidget(CustomWidgetType)
	{
	}

	virtual void DrawImmediate(GS::EWidgetBackend backendType) override;
};
