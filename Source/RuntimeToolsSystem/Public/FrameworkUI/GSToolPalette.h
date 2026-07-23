#pragma once

#include "UObject/Object.h"
#include <memory>

#include "GSToolPalette.generated.h"

namespace GS { class ControlPanel; }
namespace GS { class Widget; }
class UGSToolManager;

enum class EGSToolPaletteTab : uint8
{
	Model	= 0,
	Texture	= 1
};

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSToolPalette : public UObject
{
	GENERATED_BODY()
public:
	void Initialize();
	void UpdateToolSet(UGSToolManager* ToolManager);

	std::shared_ptr<GS::Widget> GetWidget() const;

	EGSToolPaletteTab GetActiveTab() const { return ActiveTab; }
	void SetActiveTab(EGSToolPaletteTab NewTab) { ActiveTab = NewTab; RebuildToolList(); }

	// Re-populates the panel's tool-button list using the cached ToolManager,
	// filtered by the current ActiveTab. Reuses the existing ControlPanel widget
	// (no recreation), so any registered WidgetScene pointer stays valid.
	void RebuildToolList();

protected:
	std::shared_ptr<GS::ControlPanel> ControlPanel;

	TWeakObjectPtr<UGSToolManager> CachedToolManager;

	EGSToolPaletteTab ActiveTab = EGSToolPaletteTab::Model;
};