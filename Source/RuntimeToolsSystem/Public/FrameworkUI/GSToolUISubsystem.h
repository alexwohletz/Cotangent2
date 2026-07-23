#pragma once

//#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/FunctionRef.h"
#include "FrameworkUI/GSInteractiveToolUI.h"

#include "GSToolUISubsystem.generated.h"

class UImGuiWidgetView;
class UGSToolManager;
class UInteractiveTool;
class UGSToolPalette;
class UGSAcceptCancelPanel;
class UGSToolSettingsPanel;
class UGSSceneBrowser;
class UGSShortcutsViewer;
class UGSHistoryBrowser;
class UGSMenu;
namespace GS { class Widget; }
namespace GS { class TopLevelWidget; }
namespace GS { class WidgetScene; }
namespace GS { struct TopLevelWidgetConfig; }


UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSToolUISubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
	//
	// Small hack to workaround the fact that you generally need the UGameInstance pointer to
	// look up a GameInstance subsystem. We store the pointer and then allow ::Get() to return it (ie actually a Singleton)
	//
public:
	static void InitializeSingleton(UGSToolUISubsystem* Subsystem);
	static UGSToolUISubsystem* Get();
protected:
	static UGSToolUISubsystem* InstanceSingleton;

public:
	virtual void Deinitialize() override;


public:
	void InitializeStandardUIElements();
	void InitializeImGui(UWorld* TargetWorld);
	void AutoRegisterToolUIs();

	void RegisterToolUI(UClass* ToolClass, TSubclassOf<UGSInteractiveToolUI> ToolUIClass);
	UGSInteractiveToolUI* ConstructToolUIForToolClass(UClass* ToolClass, UObject* UseOuter);

	void RegisterAppMenu(UGSMenu* Menu);
	void EnumerateMenus(TFunctionRef<void(UGSMenu* Menu)> MenuFunc);

	//
	// External top-level panel registration. Used by app-level UObjects that own a GS::Widget
	// (e.g. UCTStampBrowser) which should appear as a top-level panel in the WidgetScene.
	// The Panel UObject is kept alive via a UPROPERTY array; the Widget is registered with
	// the WidgetScene. Pair every Register call with an Unregister call.
	//
	void RegisterTopLevelPanel(UObject* Panel, std::shared_ptr<GS::Widget> Widget,
		const GS::TopLevelWidgetConfig& Config);
	void UnregisterTopLevelPanel(UObject* Panel, std::shared_ptr<GS::Widget> Widget);

	virtual void OnAppInitializationComplete();

	virtual void UpdateToolPalette();

	virtual void UpdateOnTick();

	virtual bool IsShortcutsViewerVisible() const;
	virtual void ToggleShortcutsVisibility();

	virtual bool IsHistoryViewerVisible() const;
	virtual void ToggleHistoryVisibility();

protected:
	UPROPERTY()
	TObjectPtr<UGSToolPalette> ToolPalette;

	UPROPERTY()
	TObjectPtr<UGSAcceptCancelPanel> AcceptCancelPanel;

	UPROPERTY()
	TObjectPtr<UGSToolSettingsPanel> ToolSettingsPanel;

	UPROPERTY()
	TObjectPtr<UGSSceneBrowser> SceneBrowser;

	UPROPERTY()
	TObjectPtr<UGSShortcutsViewer> ShortcutsViewer;

	UPROPERTY()
	TObjectPtr<UGSHistoryBrowser> HistoryBrowser;

	UPROPERTY()
	TObjectPtr<UImGuiWidgetView> ImGuiView;

	TSharedPtr<GS::WidgetScene> WidgetScene;

	virtual void OnToolStarted(UGSToolManager* ToolManager, UInteractiveTool* Tool);
	virtual void OnToolEnded(UGSToolManager* ToolManager, UInteractiveTool* Tool);

	TMap<UClass*, TSubclassOf<UGSInteractiveToolUI>> RegisteredToolUIs;

	UPROPERTY()
	TArray<TObjectPtr<UGSMenu>> RegisteredAppMenus;

	UPROPERTY()
	TArray<TObjectPtr<UObject>> ExternalTopLevelPanels;

public:
	void EnumerateTopLevelWidgets(
		GS::FunctionRef<void( std::shared_ptr<GS::TopLevelWidget> WidgetPtr)> TopLevelWidgetFunc );



};