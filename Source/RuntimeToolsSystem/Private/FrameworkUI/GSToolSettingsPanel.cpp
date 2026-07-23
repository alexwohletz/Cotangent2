#include "FrameworkUI/GSToolSettingsPanel.h"

#include "InteractiveTool.h"

#include "WidgetModel/GSUIControlPanel.h"
#include "RuntimeToolsFramework/GSToolManager.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "FrameworkUI/GSToolUISubsystem.h"

#include "WidgetModel/GSUIWidgetScene.h"

// todo there should be some kind of auto-registration? maybe this gets registered w/ GSToolManager?
#include "Tools/RuntimeCreateModelGridTool.h"
#include "Tools/GSMeshBooleanTool.h"
#include "Tools/GSAddPrimitiveTool.h"
#include "Tools/ModelGridEditorTool.h"
#include "Tools/GSAppExportMeshTool.h"
#include "Tools/GSMakeSolidTool.h"
#include "Tools/GSRemeshMeshTool.h"
#include "Tools/GSDynamicMeshSculptTool.h"
#include "Tools/GSPlaneCutTool.h"
#include "Tools/GSTriSelectTool.h"
#include "Tools/GSMeshAutoRepairTool.h"

#include "ToolUI/ToolUIClasses.h"
#include "ToolUI/EditModelGridToolUI.h"





void UGSToolSettingsPanel::Initialize()
{
	SettingsPanel = std::make_shared<GS::ControlPanel>("Tool Settings");
	bSceneUpdatePending = false;
}




void UGSToolSettingsPanel::OnBeginTool(UInteractiveTool* Tool)
{
	URuntimeToolsFrameworkSubsystem* ToolSubsytem = URuntimeToolsFrameworkSubsystem::Get();
	
	SettingsPanel->ClearAll();
	SettingsPanel->SetEnableAdvancedToggle(false);
	SettingsPanel->ResetTitleBarMenu();
	ActiveToolUI = nullptr;
	
	ActiveTool = Tool;
	
	UClass* ToolClass = Tool->GetClass();
	UGSInteractiveToolUI* NewToolUI = UGSToolUISubsystem::Get()->ConstructToolUIForToolClass(ToolClass, this);
	if (NewToolUI != nullptr)
	{
		NewToolUI->InitializeUI(Tool, SettingsPanel);
		ActiveToolUI = NewToolUI;
	}
	else if (URuntimeCreateModelGridTool* CreateGridTool = Cast<URuntimeCreateModelGridTool>(Tool))
	{
		UGSCreateModelGridToolUI* ToolUI = NewObject<UGSCreateModelGridToolUI>(this);
		ToolUI->Initialize(CreateGridTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}
	if (UModelGridEditorTool* EditGridTool = Cast<UModelGridEditorTool>(Tool))
	{
		UGSModelGridEditorToolUI* ToolUI = NewObject<UGSModelGridEditorToolUI>(this);
		ToolUI->Initialize(EditGridTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}
	else if (UGSMeshBooleanTool* MeshBooleanTool = Cast<UGSMeshBooleanTool>(Tool))
	{
		UGSMeshBooleanToolUI* ToolUI = NewObject<UGSMeshBooleanToolUI>(this);
		ToolUI->Initialize(MeshBooleanTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}
	else if (UGSAddBoxPrimitiveTool* AddBoxTool = Cast<UGSAddBoxPrimitiveTool>(Tool))
	{
		UGSAddBoxPrimitiveToolUI* ToolUI = NewObject<UGSAddBoxPrimitiveToolUI>(this);
		ToolUI->Initialize(AddBoxTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}
	else if (UGSMakeSolidTool* MakeSolidTool = Cast<UGSMakeSolidTool>(Tool))
	{
		UGSMakeSolidToolUI* ToolUI = NewObject<UGSMakeSolidToolUI>(this);
		ToolUI->Initialize(MakeSolidTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}
	else if (UGSMeshAutoRepairTool* RepairMeshTool = Cast<UGSMeshAutoRepairTool>(Tool))
	{
		UGSMeshAutoRepairToolUI* ToolUI = NewObject<UGSMeshAutoRepairToolUI>(this);
		ToolUI->Initialize(RepairMeshTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}
	else if (UGSRemeshMeshTool* RemeshMeshTool = Cast<UGSRemeshMeshTool>(Tool))
	{
		UGSRemeshMeshToolUI* ToolUI = NewObject<UGSRemeshMeshToolUI>(this);
		ToolUI->Initialize(RemeshMeshTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}
	else if (UGSDynamicMeshSculptTool* DMeshSculptTool = Cast<UGSDynamicMeshSculptTool>(Tool))
	{
		UGSDynamicMeshSculptToolUI* ToolUI = NewObject<UGSDynamicMeshSculptToolUI>(this);
		ToolUI->Initialize(DMeshSculptTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}
	else if (UGSPlaneCutTool* PlaneCutTool = Cast<UGSPlaneCutTool>(Tool))
	{
		UGSPlaneCutToolUI* ToolUI = NewObject<UGSPlaneCutToolUI>(this);
		ToolUI->Initialize(PlaneCutTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}
	else if (UGSTriSelectTool* TriSelectTool = Cast<UGSTriSelectTool>(Tool))
	{
		UGSTriSelectToolUI* ToolUI = NewObject<UGSTriSelectToolUI>(this);
		ToolUI->Initialize(TriSelectTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}
	else if (UGSAppExportMeshesTool* ExportMeshesTool = Cast<UGSAppExportMeshesTool>(Tool))
	{
		UGSExportMeshesToolUI* ToolUI = NewObject<UGSExportMeshesToolUI>(this);
		ToolUI->Initialize(ExportMeshesTool, SettingsPanel);
		ActiveToolUI = ToolUI;
	}

	if (ActiveToolUI != nullptr) 
	{
		check(ActiveToolWidgets.Num() == 0);
		ActiveToolUI->EnumerateAdditionalTopLevelWidgets([&](GS::WidgetPtr topLevelWidget, const GS::TopLevelWidgetConfig& topLevelConfig) {
			ActiveToolWidgets.Add( FToolWidget{ topLevelWidget,topLevelConfig} );
		});

		bSceneUpdatePending = true;
	}
}

void UGSToolSettingsPanel::OnEndTool()
{
	check(PendingRemoveWidgets.Num() == 0);
	PendingRemoveWidgets = ActiveToolWidgets;
	ActiveToolWidgets.Reset();
	SettingsPanel->ClearAll();
	ActiveToolUI = nullptr;
	ActiveTool.Reset();
	bSceneUpdatePending = true;
}

void UGSToolSettingsPanel::UpdateWidgetScene(GS::WidgetScene& Scene)
{
	if (bSceneUpdatePending)
	{
		if (PendingRemoveWidgets.Num() > 0) {
			for (const FToolWidget& toolWidgetInfo : PendingRemoveWidgets)
				Scene.RemoveWidget(toolWidgetInfo.Widget);
			PendingRemoveWidgets.Reset();
		}

		Scene.RemoveWidget(SettingsPanel);
		if (ActiveToolUI) {
			GS::TopLevelWidgetConfig PanelConfig;
			PanelConfig.ViewportPlacement.bFixedPosition = true;
			PanelConfig.ViewportPlacement.AnchorPosT = GS::Vector2f(1.0f, 0.0f);
			PanelConfig.ViewportPlacement.ViewportPosT = GS::Vector2f(1.0f, 0.0f);
			PanelConfig.ViewportPlacement.FixedOffset = GS::Vector2i(0, 100);

			PanelConfig.ViewportPlacement.SizeRangeX = GS::Vector2i(15, 15);	// value are multiples of text-height
			PanelConfig.ViewportPlacement.SizeRangeY = GS::Vector2i(15, 50);
			PanelConfig.ViewportPlacement.bAutoFitX = false;
			PanelConfig.ViewportPlacement.bAutoFitY = true;

			GS::TopLevelWidgetPtr PanelTLPtr = Scene.FindOrAddWidget(SettingsPanel, PanelConfig);

			for (FToolWidget& toolWidgetInfo : ActiveToolWidgets)
			{
				GS::TopLevelWidgetPtr ExtraTLPtr = Scene.FindOrAddWidget(toolWidgetInfo.Widget, toolWidgetInfo.TLConfig);
			}
		}
	}

}