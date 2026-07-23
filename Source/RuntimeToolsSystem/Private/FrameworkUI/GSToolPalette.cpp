#include "FrameworkUI/GSToolPalette.h"

#include "InteractiveTool.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "RuntimeToolsFramework/GSToolManager.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"

#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIActionButton.h"

#include <algorithm>
#include <utility>
#include <vector>

void UGSToolPalette::Initialize()
{
	ControlPanel = std::make_shared<GS::ControlPanel>();
}

std::shared_ptr<GS::Widget> UGSToolPalette::GetWidget() const
{
	return ControlPanel;
}

void UGSToolPalette::UpdateToolSet(UGSToolManager* ToolManager)
{
	CachedToolManager = ToolManager;

	// "##" prefix gives the window a stable ImGui ID while suppressing the title
	// text — the title bar still renders so we can draw Model/Texture tabs into it.
	ControlPanel = std::make_shared<GS::ControlPanel>("##GSToolPalette");

	ControlPanel->SetTitleBarTabs({ "Model", "Texture" }, (int)ActiveTab);
	TWeakObjectPtr<UGSToolPalette> WeakSelf(this);
	ControlPanel->SetOnTitleBarTabChanged([WeakSelf](int NewIndex) {
		if (UGSToolPalette* Self = WeakSelf.Get())
		{
			Self->ActiveTab = (EGSToolPaletteTab)NewIndex;
			Self->RebuildToolList();
		}
	});

	RebuildToolList();
}


void UGSToolPalette::RebuildToolList()
{
	if (!ControlPanel)
		return;
	UGSToolManager* ToolManager = CachedToolManager.Get();
	if (!ToolManager)
		return;

	URuntimeToolsFrameworkSubsystem* ToolSubsytem = URuntimeToolsFrameworkSubsystem::Get();

	const EGSToolType FilterMask =
		(ActiveTab == EGSToolPaletteTab::Texture) ? EGSToolType::Texture : EGSToolType::Model;

	ControlPanel->ClearAll();
	ControlPanel->BeginSection();
	// Force an exact width fit next frame so the panel shrinks instantly when the
	// new tab's tools are narrower than the old set's.
	ControlPanel->RequestResize();

	// Per-tab hardcoded priorities at which to insert a vertical spacer in the
	// rendered list. Each ID is inserted as a (nullptr, priority) entry so it
	// sorts into position alongside the real tools; the second loop turns each
	// nullptr into ControlPanel->AddSpacer(). With stable_sort + ascending sort,
	// a spacer with priority N appears AFTER all tools with priority <= N and
	// BEFORE any tool with priority > N.
	static const TArray<int> ModelTabSpacerIDs   = { -1, 59, 169, 189, 299, 999 };
	static const TArray<int> TextureTabSpacerIDs = { -1, 59, 199, 299, 999 };
	const TArray<int>& SpacerIDs = (ActiveTab == EGSToolPaletteTab::Texture)
		? TextureTabSpacerIDs : ModelTabSpacerIDs;

	// First pass: collect filtered (button, priority) pairs.
	std::vector<std::pair<GS::ActionButtonPtr, int>> Buttons;
	ToolManager->EnumerateTools([&](const UGSToolManager::FToolInfoExt& ToolInfo) {
		if ((ToolInfo.ToolType & FilterMask) == EGSToolType::None)
			return;

		FString ToolName = ToolInfo.Identifier;
		GS::ActionButtonPtr ToolButton = std::make_shared<GS::ActionButton>(
			TCHAR_TO_UTF8(*ToolName),
			GS::ActionSource::MakeAction([ToolSubsytem, toolid=ToolInfo.Identifier]() { ToolSubsytem->BeginToolByName(toolid); })
		);
		Buttons.emplace_back(std::move(ToolButton), ToolInfo.ToolPriority);
	});

	// Insert nullptr-spacer markers at the hardcoded priorities for this tab.
	for (int SpacerPriority : SpacerIDs)
	{
		Buttons.emplace_back(GS::ActionButtonPtr(), SpacerPriority);
	}

	// Sort by priority ascending (lower priority appears first). stable_sort
	// preserves registration order for ties.
	std::stable_sort(Buttons.begin(), Buttons.end(),
		[](const std::pair<GS::ActionButtonPtr, int>& A, const std::pair<GS::ActionButtonPtr, int>& B) {
			return A.second < B.second;
		});

	// Second pass: add the sorted entries to the panel. A null button is a
	// spacer marker — emit AddSpacer() instead of AddWidget().
	for (auto& Entry : Buttons)
	{
		if (Entry.first)
			ControlPanel->AddWidget(Entry.first);
		else
			ControlPanel->AddSpacer(0.05f);		// spacer counts as an item and so the gap is already substantial
	}
}