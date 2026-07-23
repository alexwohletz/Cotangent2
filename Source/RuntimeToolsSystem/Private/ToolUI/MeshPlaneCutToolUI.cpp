#include "ToolUI/ToolUIClasses.h"
#include "Tools/GSPlaneCutTool.h"
#include "ToolUI/ToolUIBuilder.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;




void UGSPlaneCutToolUI::Initialize(
	UGSPlaneCutTool* Tool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UGSInteractiveToolUI::Initialize(settingsPanel);

	settingsPanel->SetEnableAdvancedToggle(true);

	UPlaneCutToolProperties* CutProps = Tool->GetPlaneCutProperties();

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Fill Holes", &CutProps->bFillCutHole));

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Fill Open Areas", &CutProps->bFillSpans)
		.SetTooltip("Try to fill non-closed areas of the Cut plane")
	);

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Simplify Cut", &CutProps->bSimplifyAlongCut,
			[settingsPanel]() { return settingsPanel->GetAdvancedToggleState(); })
		.SetHideIfDisabled(true)
		.SetTooltip("Reduce the number of extra triangles added by the Cut")
	);

	settingsPanel->BeginSection("Output");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Both Sides", &CutProps->bKeepBothHalves)
		.SetTooltip("Keep both sides of the cut, with an optional Gap")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderDouble("Gap Width", 
			[CutProps]() { return (double)CutProps->SpacingBetweenHalves; },
			[CutProps](double NewValue) { return CutProps->SpacingBetweenHalves = (float)NewValue; },
			Vector2d(0, 100), Vector2d(0.0, 9999),
			[CutProps] { return CutProps->bKeepBothHalves; }).SetHideIfDisabled() );

	// todo does this apply to separate pieces w/o keep both halves?
	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("New Objects", &CutProps->bExportSeparatedPiecesAsNewMeshAssets,
			[CutProps, settingsPanel]() { return CutProps->bKeepBothHalves && settingsPanel->GetAdvancedToggleState(); })
		.SetHideIfDisabled()
		.SetTooltip("Create a new Mesh for the other side of the Cut")
	);

	settingsPanel->BeginSection("Visualization");

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Show Preview", &CutProps->bShowPreview,
			[settingsPanel]() { return settingsPanel->GetAdvancedToggleState(); })
		.SetHideIfDisabled(true)
		.SetTooltip("Disable the live preview of the Cut (useful for huge meshes)")
	);

	settingsPanel->BeginSection("Operations");

	GS::ActionButtonPtr FlipPlaneButton = std::make_shared<GS::ActionButton>("Flip Plane",
		GS::ActionSource::MakeAction(
			[Tool]() { Tool->ApplyFlipPlane(); })
	);
	settingsPanel->AddWidget(FlipPlaneButton);

	//GS::ActionButtonPtr NextCutButton = std::make_shared<GS::ActionButton>("Next Cut",
	//	GS::ActionSource::MakeAction(
	//		[Tool]() { Tool->ApplyCut(); })
	//);
	//settingsPanel->AddWidget(NextCutButton);

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
};