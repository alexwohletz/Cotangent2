#include "ToolUI/CTMeasureToolUI.h"
#include "Tools/CTMeasureTool.h"
#include "ToolUI/ToolUIBuilder.h"
#include "Platform/GSPlatformSubsystem.h"
#include "MeshScene/GSSceneSettings.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "WidgetModel/GSUICheckbox.h"
#include "WidgetModel/GSUIRealSlider.h"
#include "WidgetModel/GSUIIntSlider.h"
#include "WidgetModel/GSUIEnumComboSelector.h"
#include "WidgetModel/GSUIActionButton.h"
#include "WidgetModel/GSUITextEntry.h"
#include "WidgetModel/GSUITextView.h"
#include "WidgetModel/GSUIWidgetFactory.h"

#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"


#define LOCTEXT_NAMESPACE "UCTMeasureToolUI"

using namespace GS;

UClass* UCTMeasureToolUI::GetSupportedToolClass() const
{
	return GetDefault<UCTMeasureTool>()->GetClass();
}

void UCTMeasureToolUI::InitializeUI(
	UInteractiveTool* BaseTool,
	std::shared_ptr<GS::ControlPanel> settingsPanel)
{
	UCTMeasureTool* Tool = Cast<UCTMeasureTool>(BaseTool);
	if (!ensure(Tool))
		return;

	this->ToolWeakPtr = Tool;

	UGSInteractiveToolUI::Initialize(settingsPanel);

	UCTMeasureToolSettings* ToolSettings = Tool->Settings;
	//UBrushBaseProperties* BrushProps = Tool->BrushProperties;

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTMeasureToolMode>("Mode", &ToolSettings->MeasureMode,
			{ {(int)ECTMeasureToolMode::PointToPoint, "Point to Point"},
			  {(int)ECTMeasureToolMode::MinThickness, "Min Thickness"},
			  {(int)ECTMeasureToolMode::EnclosingCircle, "Part Diameter"}
			}));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTMeasureToolDirection>("Direction", &ToolSettings->Direction,
			{ {(int)ECTMeasureToolDirection::Normal, "Normal"},
			  {(int)ECTMeasureToolDirection::AxisX, "X Axis"},
			  {(int)ECTMeasureToolDirection::AxisY, "Y Axis"},
			  {(int)ECTMeasureToolDirection::AxisZ, "Z Axis"}
			}));

	auto IsAxisFunc = [ToolSettings]() { return ToolSettings->Direction == ECTMeasureToolDirection::AxisX
		|| ToolSettings->Direction == ECTMeasureToolDirection::AxisY || ToolSettings->Direction == ECTMeasureToolDirection::AxisZ; };

	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("World Axes", &ToolSettings->bWorldFrame, IsAxisFunc));

	settingsPanel->AddWidget(
		WidgetFactory::EnumDropDown<ECTMeasureToolSnapMode>("SnapTo", &ToolSettings->SnapMode,
			{ {(int)ECTMeasureToolSnapMode::None, "None"},
			  {(int)ECTMeasureToolSnapMode::Vertices, "Vertices"},
			  {(int)ECTMeasureToolSnapMode::Edges, "Edges"},
			  {(int)ECTMeasureToolSnapMode::Centroids, "Tri/Edge Centers"}
			}));

	settingsPanel->AddWidget(
		WidgetFactory::SliderInt32("Decimals", &ToolSettings->NumDecimals, Vector2i(0, 5), Vector2i(0, 5)));

	settingsPanel->AddWidgetRow(
		WidgetFactory::TextView("Current", [Tool]() { return TCHAR_TO_ANSI(*Tool->GetCurrentMeasurementString()); }, false)
			.SetHideLabel(true),
		WidgetFactory::TextView("Average", [Tool]() { return TCHAR_TO_ANSI(*Tool->GetCurrentAvgString()); }, false)
			.SetHideLabel(true)
	);
	settingsPanel->AddWidgetRow(
		WidgetFactory::TextView("Min", [Tool]() { return TCHAR_TO_ANSI(*Tool->GetCurrentMinMaxString(false)); }, false)
			.SetHideLabel(true),
		WidgetFactory::TextView("Max", [Tool]() { return TCHAR_TO_ANSI(*Tool->GetCurrentMinMaxString(true)); }, false)
			.SetHideLabel(true)
	);

	settingsPanel->BeginSection("Saved Measurements");

	settingsPanel->AddWidgetRow(
		WidgetFactory::ActionButton("Save", [Tool, ToolSettings]() { Tool->SaveCurrentMeasurement(ToolSettings->SavedMeasureName); })
			.SetTooltip("Keep the current Measurement and begin another. (All measures will be lost on Tool exit)"),
		WidgetFactory::ActionButton("Clear All", [Tool]() { Tool->ClearMeasurements(); })
			.SetTooltip("Discard all saved Measurements")
	);

	settingsPanel->AddWidget(
		WidgetFactory::TextEntry("Name",
			[ToolSettings]() { return TCHAR_TO_ANSI(*ToolSettings->SavedMeasureName); },
			[ToolSettings](std::string newString) { ToolSettings->SavedMeasureName = ANSI_TO_TCHAR(newString.c_str()); })
				.SetTooltip("Name/Identifier that will be assigned to new Saved Measurements")
	);


	settingsPanel->AddWidget(
		WidgetFactory::Checkbox("Show Saved", &ToolSettings->bShowSaved, [Tool]() { return Tool->NumSavedMeasurements() > 0; })
			.SetTooltip("Show/Hide the set of saved Measurements")
	);

	settingsPanel->AddWidget(
		WidgetFactory::ActionButton("Save Measurements to CSV", [this]() { this->SaveCurrentMeasurementsToCSV(); })
			.SetTooltip("Save the current set of Measurements to a CSV file on disk")
	);

	std::shared_ptr<GS::SimpleMenuSource> Menu = GS::BuildDefaultToolSettingsMenu(Tool);
	settingsPanel->SetTitleBarMenu(Menu);
}


void UCTMeasureToolUI::SaveCurrentMeasurementsToCSV()
{
	if (!ToolWeakPtr.IsValid())
		return;

	const TCHAR* PointToPointName = TEXT("PointToPoint");
	const TCHAR* ThicknessName = TEXT("MinThickness");
	const TCHAR* RadialName = TEXT("MinDiameter");

	TArray<FString> Lines;
	Lines.Add(TEXT("Name,Type,Measurement"));

	ToolWeakPtr.Pin()->EnumerateSavedMeasurements(
		[&](ECTMeasureToolMode MeasureType, FString Name, FVector3d Measurement)
		{
			switch (MeasureType) {
				case ECTMeasureToolMode::PointToPoint: {
					Lines.Add(FString::Printf(TEXT("%s,%s,%f"), *Name, PointToPointName, Measurement.X));
					break;
				}
				case ECTMeasureToolMode::MinThickness: {
					Lines.Add(FString::Printf(TEXT("%s,%s,%f"), *Name, ThicknessName, Measurement.X));
					break;
				}
				case ECTMeasureToolMode::EnclosingCircle: {
					Lines.Add(FString::Printf(TEXT("%s,%s,%f"), *Name, RadialName, Measurement.X));
					break;
				}
			}
		});
	if (Lines.Num() == 1)
		return;

	static const FString CSVFileFilter(TEXT("CSV File (*.csv)|*.csv"));
	FString SaveFilePath;
	bool bSelected = UGSPlatformSubsystem::GetPlatformAPI().ShowModalSaveFileDialog(
		TEXT("Save Measurements As CSV..."), UGSSceneSettings::GetLastOpenSceneFolder(), TEXT("measurements.csv"), CSVFileFilter, SaveFilePath);
	if (!bSelected)
		return;

	bool bOK = FFileHelper::SaveStringArrayToFile(Lines, *SaveFilePath);
	if (!bOK) {
		FMessageDialog::Open(EAppMsgType::Ok,
			FText::Format(LOCTEXT("FileSaveError", "Error writing CSV to file {0}"), FText::FromString(SaveFilePath)));
	}

}


#undef LOCTEXT_NAMESPACE