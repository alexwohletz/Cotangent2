#include "ToolUI/CTMeshLabelToolUI.h"
#include "Tools/CTMeshLabelTool.h"
#include "ToolUI/ToolUIBuilder.h"


#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUITextEntry.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUIWidgetFactory.h"

using namespace GS;

UClass* UCTMeshLabelToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTMeshLabelTool>()->GetClass();
}

void UCTMeshLabelToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTMeshLabelTool* Tool = Cast<UCTMeshLabelTool>(BaseTool);
	if (!ensure(Tool))
		return;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTMeshLabelToolSettings* ToolSettings = Tool->Settings;
	//UBrushBaseProperties* BrushProps = Tool->BrushProperties;

	settingsPanel->AddWidget(
		WidgetFactory::TextEntry("Text",
			[ToolSettings]() {
				return std::string(TCHAR_TO_ANSI(*ToolSettings->Text));
			},
			[ToolSettings](std::string newString) {
				ToolSettings->Text = ANSI_TO_TCHAR(newString.c_str());
			}, 
			nullptr, true )
		.SetTooltip("Ctrl+Enter to update")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Font Size", &ToolSettings->CharHeight, Vector2d(0.0, 50.0), Vector2d(0.0, 1000.0))
			.SetTooltip("Font-Size / Height of text characters (in world units)  [Ctrl + Shift + RightMouse]")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Rotation", &ToolSettings->Rotation, Vector2d(-180, 180.0), Vector2d(-360, 360))
			.SetTooltip("3D Rotation applied to Mesh local parameterization used to embed text  [Shift + RightMouse]")
	);

	settingsPanel->AddWidget(
		WidgetFactory::SliderFloat("Offset", &ToolSettings->Height, Vector2d(-25, 25.0), Vector2d(-1000, 1000.0))
			.SetTooltip("Inset/Outset distance that text will be extruded   [Ctrl + RightMouse]")
	);

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTMeshLabelOffsetMode>("Extrude Mode", &ToolSettings->OffsetMode,
			{ {(int)ECTMeshLabelOffsetMode::Wrapped, "Wrap"},
			  {(int)ECTMeshLabelOffsetMode::Fixed, "Straight"}
			})
		.SetTooltip("Type of extrusion used for text   [q]\n\n" \
			"[Wrap] text will wrap around the surface and be offset by local normals\n" \
			"[Straight] text will be offset in a constant direction (normal at center point)"
		)
	);

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}
