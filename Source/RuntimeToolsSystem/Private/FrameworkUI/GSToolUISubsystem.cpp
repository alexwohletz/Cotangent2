#include "FrameworkUI/GSToolUISubsystem.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "FrameworkUI/GSToolPalette.h"
#include "FrameworkUI/GSAcceptCancelPanel.h"
#include "FrameworkUI/GSToolsettingsPanel.h"
#include "FrameworkUI/GSSceneBrowser.h"
#include "FrameworkUI/GSHotkeysPanel.h"
#include "FrameworkUI/GSHistoryBrowser.h"
#include "FrameworkUI/ImGuiWidgetView.h"
#include "WidgetModel/GSUIWidgetScene.h"
#include "UObject/UObjectIterator.h"


UGSToolUISubsystem* UGSToolUISubsystem::InstanceSingleton = nullptr;

void UGSToolUISubsystem::InitializeSingleton(UGSToolUISubsystem* Subsystem)
{
	check(InstanceSingleton == nullptr);
	InstanceSingleton = Subsystem;
}


UGSToolUISubsystem* UGSToolUISubsystem::Get()
{
	check(InstanceSingleton);
	return InstanceSingleton;
}


void UGSToolUISubsystem::Deinitialize()
{
	InstanceSingleton = nullptr;
}


bool UGSToolUISubsystem::IsShortcutsViewerVisible() const
{
	return ShortcutsViewer->GetWidget()->GetIsVisible();
}
void UGSToolUISubsystem::ToggleShortcutsVisibility()
{
	ShortcutsViewer->GetWidget()->SetIsVisible( !ShortcutsViewer->GetWidget()->GetIsVisible() );
}

bool UGSToolUISubsystem::IsHistoryViewerVisible() const
{
	return HistoryBrowser->GetWidget()->GetIsVisible();
}
void UGSToolUISubsystem::ToggleHistoryVisibility()
{
	HistoryBrowser->GetWidget()->SetIsVisible( !HistoryBrowser->GetWidget()->GetIsVisible() );
}

void UGSToolUISubsystem::InitializeStandardUIElements()
{
	WidgetScene = MakeShared<GS::WidgetScene>();

	ToolPalette = NewObject<UGSToolPalette>(this);
	ToolPalette->Initialize();

	{
		AcceptCancelPanel = NewObject<UGSAcceptCancelPanel>(this);
		AcceptCancelPanel->Initialize();

		GS::TopLevelWidgetConfig AcceptCancelConfig;
		AcceptCancelConfig.ViewportPlacement.bFixedPosition = true;
		AcceptCancelConfig.ViewportPlacement.AnchorPosT = GS::Vector2f(0.5f, 1.0f);
		AcceptCancelConfig.ViewportPlacement.ViewportPosT = GS::Vector2f(0.5f, 1.0f);
		AcceptCancelConfig.ViewportPlacement.FixedOffset = GS::Vector2i(0, 25);
		AcceptCancelConfig.ViewportPlacement.SetFixedSize(15, 1);
		AcceptCancelConfig.ViewportPlacement.bAutoFitY = true;		// overrides Y fixed size

		GS::TopLevelWidgetPtr InfoPtr = WidgetScene->FindOrAddWidget(AcceptCancelPanel->GetWidget(), AcceptCancelConfig);
	}

	{
		ToolSettingsPanel = NewObject<UGSToolSettingsPanel>(this);
		ToolSettingsPanel->Initialize();
	}

	{
		SceneBrowser = NewObject<UGSSceneBrowser>(this);
		SceneBrowser->Initialize();

		GS::TopLevelWidgetConfig SceneBrowserConfig;
		SceneBrowserConfig.ViewportPlacement.bFixedPosition = true;
		SceneBrowserConfig.ViewportPlacement.AnchorPosT = GS::Vector2f(1.0f, 1.0f);
		SceneBrowserConfig.ViewportPlacement.ViewportPosT = GS::Vector2f(1.0f, 1.0f);
		SceneBrowserConfig.ViewportPlacement.SizeRangeX = GS::Vector2i(15, 15);
		SceneBrowserConfig.ViewportPlacement.SizeRangeY = GS::Vector2i(8, 14);
		SceneBrowserConfig.ViewportPlacement.bAutoFitY = true;
		//SceneBrowserConfig.ViewportPlacement.FixedOffset = GS::Vector2i(0, 25);
		//SceneBrowserConfig.ViewportPlacement.bFixedDimensions = true;
		//SceneBrowserConfig.ViewportPlacement.FixedSize = GS::Vector2i(400, 0);

		/*GS::TopLevelWidgetPtr InfoPtr = */WidgetScene->FindOrAddWidget(SceneBrowser->GetWidget(), SceneBrowserConfig);

	}

	{
		ShortcutsViewer = NewObject<UGSShortcutsViewer>(this);
		ShortcutsViewer->Initialize();
		ShortcutsViewer->GetWidget()->SetIsVisible(false);

		GS::TopLevelWidgetConfig ShortcutsConfig;
		ShortcutsConfig.ViewportPlacement.bFixedPosition = false;
		//HotkeysConfig.ViewportPlacement.AnchorPosT = GS::Vector2f(1.0f, 0.0f);
		//HotkeysConfig.ViewportPlacement.ViewportPosT = GS::Vector2f(1.0f, 0.0f);
		//HotkeysConfig.ViewportPlacement.SizeRangeX = GS::Vector2i(15, 15);
		//HotkeysConfig.ViewportPlacement.SizeRangeY = GS::Vector2i(8, 14);
		ShortcutsConfig.ViewportPlacement.bAutoFitX = true;
		ShortcutsConfig.ViewportPlacement.bAutoFitY = true;
		//HotkeysConfig.ViewportPlacement.FixedOffset = GS::Vector2i(0, 25);
		/*GS::TopLevelWidgetPtr InfoPtr = */WidgetScene->FindOrAddWidget(ShortcutsViewer->GetWidget(), ShortcutsConfig);
	}

	{
		// Debug history viewer — floating, hidden until opened from Debug > History.
		HistoryBrowser = NewObject<UGSHistoryBrowser>(this);
		HistoryBrowser->Initialize();
		HistoryBrowser->GetWidget()->SetIsVisible(false);

		GS::TopLevelWidgetConfig HistoryConfig;
		HistoryConfig.ViewportPlacement.bFixedPosition = false;
		HistoryConfig.ViewportPlacement.bAutoFitX = true;
		HistoryConfig.ViewportPlacement.bAutoFitY = true;
		WidgetScene->FindOrAddWidget(HistoryBrowser->GetWidget(), HistoryConfig);
	}

	URuntimeToolsFrameworkSubsystem* ToolSubsytem = URuntimeToolsFrameworkSubsystem::Get();
	ToolSubsytem->OnToolStartedEvent.AddUObject(this, &UGSToolUISubsystem::OnToolStarted);
	ToolSubsytem->OnToolEndedEvent.AddUObject(this, &UGSToolUISubsystem::OnToolEnded);
}


void UGSToolUISubsystem::InitializeImGui(UWorld* TargetWorld)
{
	ImGuiView = NewObject<UImGuiWidgetView>(this);
	ImGuiView->Initialize(TargetWorld);
}

void UGSToolUISubsystem::AutoRegisterToolUIs()
{
	UClass* ToolUIBaseClass = GetDefault<UGSInteractiveToolUI>()->GetClass();
	for (TObjectIterator<UClass> It; It; ++It) {
		UClass* CurrentClass = *It;
		if (CurrentClass->IsChildOf(ToolUIBaseClass) && CurrentClass != ToolUIBaseClass)
		{
			UGSInteractiveToolUI* ToolUICDO = Cast<UGSInteractiveToolUI>(CurrentClass->GetDefaultObject());
			if (ToolUICDO != nullptr && ToolUICDO->GetSupportedToolClass() != nullptr)
				UGSToolUISubsystem::Get()->RegisterToolUI(ToolUICDO->GetSupportedToolClass(), CurrentClass);
		}
	}
}


void UGSToolUISubsystem::RegisterToolUI(UClass* ToolClass, TSubclassOf<UGSInteractiveToolUI> ToolUIClass)
{
	RegisteredToolUIs.Add(ToolClass, ToolUIClass);
}

UGSInteractiveToolUI* UGSToolUISubsystem::ConstructToolUIForToolClass(UClass* ToolClass, UObject* UseOuter)
{
	if (TSubclassOf<UGSInteractiveToolUI>* FoundClass = RegisteredToolUIs.Find(ToolClass))
	{
		if (FoundClass && *FoundClass)
		{
			UGSInteractiveToolUI* NewToolUI = NewObject<UGSInteractiveToolUI>(UseOuter, *FoundClass);
			return NewToolUI;
		}
	}
	return nullptr;
}

void UGSToolUISubsystem::RegisterAppMenu(UGSMenu* Menu)
{
	// todo handle merging w/ duplicate names
	RegisteredAppMenus.Add(Menu);
}
void UGSToolUISubsystem::EnumerateMenus(TFunctionRef<void(UGSMenu* Menu)> MenuFunc)
{
	for (UGSMenu* Menu : RegisteredAppMenus)
	{
		MenuFunc(Menu);
	}
}


void UGSToolUISubsystem::RegisterTopLevelPanel(UObject* Panel, std::shared_ptr<GS::Widget> Widget,
	const GS::TopLevelWidgetConfig& Config)
{
	if (Panel)
		ExternalTopLevelPanels.AddUnique(Panel);
	if (Widget && WidgetScene)
		WidgetScene->FindOrAddWidget(Widget, Config);
}

void UGSToolUISubsystem::UnregisterTopLevelPanel(UObject* Panel, std::shared_ptr<GS::Widget> Widget)
{
	if (Widget && WidgetScene)
		WidgetScene->RemoveWidget(Widget);
	if (Panel)
		ExternalTopLevelPanels.Remove(Panel);
}


void UGSToolUISubsystem::UpdateToolPalette()
{
	if (!ToolPalette)
		return;

	// currently palette deletes and recreates widget so we have to re-add each time, dumb
	WidgetScene->RemoveWidget(ToolPalette->GetWidget());
	ToolPalette->UpdateToolSet( URuntimeToolsFrameworkSubsystem::Get()->GetToolManager() );

	GS::TopLevelWidgetConfig ToolPaletteConfig;
	ToolPaletteConfig.ViewportPlacement.bFixedPosition = true;
	ToolPaletteConfig.ViewportPlacement.FixedOffset = GS::Vector2i(0, 100);
	ToolPaletteConfig.ViewportPlacement.bAutoFitX = true;
	ToolPaletteConfig.ViewportPlacement.bAutoFitY = true;

	auto InfoPtr = WidgetScene->FindOrAddWidget(ToolPalette->GetWidget(), ToolPaletteConfig);
}


void UGSToolUISubsystem::EnumerateTopLevelWidgets(
	GS::FunctionRef<void(GS::TopLevelWidgetPtr)> TopLevelWidgetFunc)
{
	WidgetScene->EnumerateTopLevelWidgets(TopLevelWidgetFunc);
}


void UGSToolUISubsystem::OnAppInitializationComplete()
{
	ShortcutsViewer->Update();
}

void UGSToolUISubsystem::UpdateOnTick()
{
	AcceptCancelPanel->Update();

	ToolSettingsPanel->UpdateWidgetScene(*WidgetScene);
}


void UGSToolUISubsystem::OnToolStarted(UGSToolManager* ToolManager, UInteractiveTool* Tool)
{
	ToolSettingsPanel->OnBeginTool(Tool);

	ShortcutsViewer->Update();
}

void UGSToolUISubsystem::OnToolEnded(UGSToolManager* ToolManager, UInteractiveTool* Tool)
{
	ToolSettingsPanel->OnEndTool();

	ShortcutsViewer->Update();
}
