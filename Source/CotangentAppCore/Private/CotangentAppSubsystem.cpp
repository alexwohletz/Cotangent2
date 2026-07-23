#include "CotangentAppSubsystem.h"

#include "RuntimeToolsFramework/GSHotkeySubsystem.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "RuntimeToolsFramework/ToolsContextActor.h"
#include "MeshScene/GSSceneSettings.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "FrameworkUI/GSToolUISubsystem.h"
#include "CotangentHotkeys.h"

#include "Widgets/SOverlay.h"
#include "GSProxyMessageHandler.h"

#include "MeshmixerAPI.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "MeshScene/DynamicMeshSO.h"
#include "Sync/MeshmixerSync.h"
#include "AppUI/CTStampBrowser.h"
#include "AppUI/CTWeightsManager.h"
#include "AppUI/CTAPIKeysManager.h"
#include "AppUI/CTCSharpErrorDialog.h"
#include "AppUI/CTConfirmationDialog.h"
#include "FrameworkUI/GSMenu.h"
#include "WidgetModel/GSUITypes.h"

#include "GSCSharpSubsystem.h"

#include "GSToolsSystem.h"		// GS::RegisterRenderInfoProvider - feeds the Debug > Render Info panel
#include "Sam3Cpp.h"			// FSam3CppModule::GetGgmlBackendInfo - shared ggml backend registry

#define LOCTEXT_NAMESPACE "UCotangentAppSubsystem"

using namespace UE::Geometry;

UCotangentAppSubsystem* UCotangentAppSubsystem::InstanceSingleton = nullptr;

// Handle for the Debug > Render Info provider registered in Setup(); released in Deinitialize().
static int32 GGgmlRenderInfoProviderHandle = 0;

void UCotangentAppSubsystem::InitializeSingleton(UCotangentAppSubsystem* Subsystem)
{
	check(InstanceSingleton == nullptr);
	InstanceSingleton = Subsystem;
}


UCotangentAppSubsystem* UCotangentAppSubsystem::Get()
{
	check(InstanceSingleton);
	return InstanceSingleton;
}


void UCotangentAppSubsystem::Deinitialize()
{
	if (GGgmlRenderInfoProviderHandle != 0)
	{
		GS::UnregisterRenderInfoProvider(GGgmlRenderInfoProviderHandle);
		GGgmlRenderInfoProviderHandle = 0;
	}

	InstanceSingleton = nullptr;
}



class SDragDropOverlay : public SOverlay
{
public:
	virtual void OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override
	{
		UE_LOG(LogTemp, Warning, TEXT("ON_DRAG_ENTER"));
	}
	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override
	{
		UE_LOG(LogTemp, Warning, TEXT("ON_DRAG_OVER"));
		return FReply::Handled();
	}
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override
	{
		UE_LOG(LogTemp, Warning, TEXT("DROPPED!!"));
		return FReply::Handled();
	}
};



class FCotangentMessageHandler : public GS::FGSProxyMessageHandler
{
public:
	FCotangentMessageHandler(const TSharedPtr<FGenericApplicationMessageHandler>& InTargetHandler) 
		: GS::FGSProxyMessageHandler(InTargetHandler) {}

	static TArray<FString> SupportedExtensions;

	TArray<FString> LastDropFiles;

	virtual EDropEffect::Type OnDragEnterFiles(const TSharedRef< FGenericWindow >& Window, const TArray< FString >& Files) override
	{
		LastDropFiles.Reset();
		for (int i = 0; i < Files.Num(); ++i) {
			FString extension = FPaths::GetExtension(Files[i]).ToLower();
			if (SupportedExtensions.Contains(extension))
				LastDropFiles.Add(Files[i]);
		}
		return (LastDropFiles.Num() > 0) ? EDropEffect::Copy : EDropEffect::None;
	}

	virtual EDropEffect::Type OnDragOver(const TSharedPtr< FGenericWindow >& Window)
	{
		return (LastDropFiles.Num() > 0) ? EDropEffect::Copy : EDropEffect::None;
	}

	virtual EDropEffect::Type OnDragDrop(const TSharedPtr< FGenericWindow >& Window)
	{
		for (FString file : LastDropFiles) {
			UGSSceneSubsystem::Get()->ImportMeshFile(file);
		}
		LastDropFiles.Reset();

		return EDropEffect::Copy;
	}
};
TArray<FString> FCotangentMessageHandler::SupportedExtensions = { TEXT("obj"), TEXT("stl"), TEXT("gltf"), TEXT("glb") };


void UCotangentAppSubsystem::Setup(UWorld* TargetWorldIn)
{
	TargetWorld = TargetWorldIn;

	InitializeStandardHotkeys();
	InitializeMenus();

	// Surface the ggml backend/devices in the framework's Debug > Render Info panel. This module
	// is the natural bridge: it depends on both RuntimeToolsSystem (the panel/hook) and Sam3Cpp
	// (which can read the process-global ggml registry), so the framework needn't know about ggml.
	if (GGgmlRenderInfoProviderHandle == 0)
	{
		GGgmlRenderInfoProviderHandle = GS::RegisterRenderInfoProvider([](TArray<FString>& OutLines)
		{
			FSam3CppModule::GetGgmlBackendInfo(OutLines);
		});
	}

	bool bInstallDragDropHandler = true;
#if WITH_EDITOR
	if (GEditor != nullptr)
		bInstallDragDropHandler = false;
#endif

	// try to get dragdrop events so we can respond to drag-and-drop of meshes
	if (bInstallDragDropHandler)
	{

		// TODO: SDragDropOverlay will get dragdrop events if I add a fullscreen button.
		// Is there some way to make a widget that doesn't show anything but still gets dragdrop events (but does not consume clicks??)
		// Might be better than MessageHandler hack...
		// 
		//TSharedRef<SDragDropOverlay> overlay = SNew(SDragDropOverlay)
		//	+ SOverlay::Slot()
		//	.HAlign(HAlign_Fill)
		//	.VAlign(VAlign_Fill)
		//	[
		//		SNew(SButton)
		//			.Text(LOCTEXT("ResetButtonText", "THIS IS EXTREMELY LONG BUTTON TEXT DOES IT APPEAR ANYWHERE PLEASE APPEAR"))
		//	];
		//UGameViewportClient* GameViewport = GEngine->GameViewport;
		//GameViewport->AddViewportWidgetContent(overlay, 9999);

		// Install app-level message handler wrapper that intercepts dragdrop events.
		TSharedPtr<GenericApplication> GenericApp = FSlateApplication::Get().GetPlatformApplication();
		TSharedRef<FGenericApplicationMessageHandler> CurHandler = GenericApp->GetMessageHandler();
		TSharedPtr<FCotangentMessageHandler> NewMessageHandler = MakeShared<FCotangentMessageHandler>(CurHandler);
		GenericApp->SetMessageHandler(NewMessageHandler.ToSharedRef());
	}


}

void UCotangentAppSubsystem::InitializeStandardHotkeys()
{
	CT::RegisterCotangentHotkeys();
}


void UCotangentAppSubsystem::InitializeMenus()
{
	UGSToolUISubsystem* ToolUI = UGSToolUISubsystem::Get();

	// Stamp browser is a top-level panel that the Cotangent menu toggles.
	// Hidden by default and floating; the user opens it from the menu.
	StampBrowser = NewObject<UCTStampBrowser>(this);
	StampBrowser->Initialize();
	StampBrowser->Hide();

	GS::TopLevelWidgetConfig BrowserConfig;
	BrowserConfig.ViewportPlacement.bFixedPosition = false;
	BrowserConfig.ViewportPlacement.bAutoFitX = true;
	BrowserConfig.ViewportPlacement.bAutoFitY = true;
	ToolUI->RegisterTopLevelPanel(StampBrowser, StampBrowser->GetWidget(), BrowserConfig);

	// Weights Manager — companion to Stamp Browser. Lists every ML weights file on
	// disk under the shared MLWeightsDownloader Weights/ dir, with size + type, and
	// supports deletion. Hidden by default; the Cotangent menu toggles it.
	WeightsManager = NewObject<UCTWeightsManager>(this);
	WeightsManager->Initialize();
	WeightsManager->Hide();

	GS::TopLevelWidgetConfig WeightsConfig;
	// Fixed-centered placement — anchor the centre of the dialog at the centre of
	// the viewport, same pattern as CTWeightsDownloadDialog::GetDefaultDialogConfig.
	// bFixedPosition=true also marks the window non-repositionable in ImGuiWidgetView,
	// so the dialog can't be dragged off-centre.
	WeightsConfig.ViewportPlacement.bFixedPosition = true;
	WeightsConfig.ViewportPlacement.AnchorPosT = GS::Vector2f(0.5f, 0.5f);
	WeightsConfig.ViewportPlacement.ViewportPosT = GS::Vector2f(0.5f, 0.5f);
	WeightsConfig.ViewportPlacement.FixedOffset = GS::Vector2i(0, 0);
	// Pin the width to ~50 text-line-heights (≈700 px on the default font), matching
	// the visual weight of CTWeightsDownloadDialog. ImGuiWidgetView interprets
	// SizeRangeX in text-height units when both AutoFit flags are set: min==max here
	// locks the width so the auto-fit feedback can only grow the dialog vertically.
	// Without this floor/ceiling, GetContentRegionAvail() inside the buttons row
	// would let the dialog runaway-expand to the full viewport on the first frame.
	WeightsConfig.ViewportPlacement.SizeRangeX = GS::Vector2i(50, 50);
	WeightsConfig.ViewportPlacement.bAutoFitX = true;
	WeightsConfig.ViewportPlacement.bAutoFitY = true;
	ToolUI->RegisterTopLevelPanel(WeightsManager, WeightsManager->GetWidget(), WeightsConfig);

	// API Keys dialog — same fixed-centered modal placement as the Weights Manager. Persists
	// to %LOCALAPPDATA%/Cotangent2/apikeys.ini (see UCTAPIKeysManager); the menu toggles it
	// open/closed.
	APIKeysManager = NewObject<UCTAPIKeysManager>(this);
	APIKeysManager->Initialize(UCTAPIKeysManager::GetDefaultIniFilePath());
	APIKeysManager->Hide();

	GS::TopLevelWidgetConfig APIKeysConfig;
	APIKeysConfig.ViewportPlacement.bFixedPosition = true;
	APIKeysConfig.ViewportPlacement.AnchorPosT = GS::Vector2f(0.5f, 0.5f);
	APIKeysConfig.ViewportPlacement.ViewportPosT = GS::Vector2f(0.5f, 0.5f);
	APIKeysConfig.ViewportPlacement.FixedOffset = GS::Vector2i(0, 0);
	// Narrower than the Weights Manager (40 vs 50 text-line-heights) - just a couple of rows
	// of input fields, doesn't need the same horizontal real estate.
	APIKeysConfig.ViewportPlacement.SizeRangeX = GS::Vector2i(40, 40);
	APIKeysConfig.ViewportPlacement.bAutoFitX = true;
	APIKeysConfig.ViewportPlacement.bAutoFitY = true;
	ToolUI->RegisterTopLevelPanel(APIKeysManager, APIKeysManager->GetWidget(), APIKeysConfig);

	// C# runtime error dialog — informational modal shown when the C# runtime fails to
	// initialize (see UGSCSharpSubsystem::OnInitializeFailed below). Same fixed-centered
	// placement as the other dialogs; hidden until a failure fires it. Has no menu entry -
	// the only thing that opens it is the init-failure delegate.
	CSharpErrorDialog = NewObject<UCTCSharpErrorDialog>(this);
	CSharpErrorDialog->Initialize();
	CSharpErrorDialog->Hide();

	GS::TopLevelWidgetConfig CSharpErrorConfig;
	CSharpErrorConfig.ViewportPlacement.bFixedPosition = true;
	CSharpErrorConfig.ViewportPlacement.AnchorPosT = GS::Vector2f(0.5f, 0.5f);
	CSharpErrorConfig.ViewportPlacement.ViewportPosT = GS::Vector2f(0.5f, 0.5f);
	CSharpErrorConfig.ViewportPlacement.FixedOffset = GS::Vector2i(0, 0);
	CSharpErrorConfig.ViewportPlacement.SizeRangeX = GS::Vector2i(45, 45);
	CSharpErrorConfig.ViewportPlacement.bAutoFitX = true;
	CSharpErrorConfig.ViewportPlacement.bAutoFitY = true;
	ToolUI->RegisterTopLevelPanel(CSharpErrorDialog, CSharpErrorDialog->GetWidget(), CSharpErrorConfig);

	// Shared confirmation dialog — a generic modal yes/no prompt any tool/subsystem can drive via
	// ShowConfirmationDialog(). Same fixed-centered modal placement as the dialogs above; hidden
	// until a caller shows it, and has no menu entry.
	ConfirmationDialog = NewObject<UCTConfirmationDialog>(this);
	ConfirmationDialog->Initialize();
	ConfirmationDialog->Hide();

	GS::TopLevelWidgetConfig ConfirmConfig;
	ConfirmConfig.ViewportPlacement.bFixedPosition = true;
	ConfirmConfig.ViewportPlacement.AnchorPosT = GS::Vector2f(0.5f, 0.5f);
	ConfirmConfig.ViewportPlacement.ViewportPosT = GS::Vector2f(0.5f, 0.5f);
	ConfirmConfig.ViewportPlacement.FixedOffset = GS::Vector2i(0, 0);
	ConfirmConfig.ViewportPlacement.SizeRangeX = GS::Vector2i(40, 40);
	ConfirmConfig.ViewportPlacement.bAutoFitX = true;
	ConfirmConfig.ViewportPlacement.bAutoFitY = true;
	ToolUI->RegisterTopLevelPanel(ConfirmationDialog, ConfirmationDialog->GetWidget(), ConfirmConfig);

	// Surface C# runtime init failures as the modal dialog above. AddWeakLambda ties the
	// binding to this subsystem's lifetime, and the engine subsystem fires the delegate at
	// most once per process, so we don't need to unbind explicitly.
	if (UGSCSharpSubsystem* CSharpSubsystem = GEngine->GetEngineSubsystem<UGSCSharpSubsystem>())
	{
		TWeakObjectPtr<UCTCSharpErrorDialog> DialogWeak(CSharpErrorDialog);
		CSharpSubsystem->OnInitializeFailed().AddWeakLambda(this, [DialogWeak](const FString& Message)
		{
			if (UCTCSharpErrorDialog* Dialog = DialogWeak.Get())
				Dialog->Show(Message);
		});
	}

	UGSMenu* CotangentMenu = NewObject<UGSMenu>();
	CotangentMenu->MenuName = TEXT("Cotangent");
	{
		FGSMenuItem& StampBrowserItem = CotangentMenu->Items.Emplace_GetRef();
		StampBrowserItem.Name = TEXT("Stamp Browser...");
		StampBrowserItem.Tooltip = LOCTEXT("StampBrowserMenu", "Open the Stamp Browser to view available image stamps");
		TWeakObjectPtr<UCTStampBrowser> BrowserWeak(StampBrowser);
		StampBrowserItem.Action = [BrowserWeak]() {
			if (UCTStampBrowser* Browser = BrowserWeak.Get()) {
				if (Browser->IsVisible())
					Browser->Hide();
				else
					Browser->Show();
			}
		};
	}
	{
		FGSMenuItem& WeightsItem = CotangentMenu->Items.Emplace_GetRef();
		WeightsItem.Name = TEXT("Weights Manager...");
		WeightsItem.Tooltip = LOCTEXT("WeightsManagerMenu", "Open the Weights Manager to view and delete downloaded ML weight files");
		TWeakObjectPtr<UCTWeightsManager> WeightsWeak(WeightsManager);
		WeightsItem.Action = [WeightsWeak]() {
			if (UCTWeightsManager* Mgr = WeightsWeak.Get()) {
				if (Mgr->IsVisible())
					Mgr->Hide();
				else
					Mgr->Show();
			}
		};
	}
	{
		FGSMenuItem& APIKeysItem = CotangentMenu->Items.Emplace_GetRef();
		APIKeysItem.Name = TEXT("API Keys...");
		APIKeysItem.Tooltip = LOCTEXT("APIKeysMenu", "Open the API Keys dialog to set persisted keys for hosted services like Fal.AI (stored in %LOCALAPPDATA%/Cotangent2/apikeys.ini)");
		TWeakObjectPtr<UCTAPIKeysManager> APIKeysWeak(APIKeysManager);
		APIKeysItem.Action = [APIKeysWeak]() {
			if (UCTAPIKeysManager* Mgr = APIKeysWeak.Get()) {
				if (Mgr->IsVisible())
					Mgr->Hide();
				else
					Mgr->Show();
			}
		};
	}
	ToolUI->RegisterAppMenu(CotangentMenu);

	UGSMenu* MMSyncMenu = CT::CreateMeshmixerSyncMenu();
	ToolUI->RegisterAppMenu(MMSyncMenu);
}

void UCotangentAppSubsystem::Tick(float DeltaTime)
{
	// Fire any pending confirmation-dialog result outside the ImGui draw pass.
	if (ConfirmationDialog)
		ConfirmationDialog->TickDeferredDispatch();

	// if we are focused, check meshmixer availability state regularly
	if (FApp::HasFocus()) {
		CT::UpdateMeshmixerAvailableState(DeltaTime);
		CT::UpdateMeshmixerSyncState(DeltaTime);
	}
}


bool UCotangentAppSubsystem::ShowConfirmationDialog(
	const FString& Title,
	const FString& Message,
	const FString& ConfirmButtonLabel,
	const FString& CancelButtonLabel,
	TFunction<void(bool bConfirmed)> OnClosed)
{
	if (!ConfirmationDialog)
		return false;
	return ConfirmationDialog->Show(Title, Message, ConfirmButtonLabel, CancelButtonLabel, MoveTemp(OnClosed));
}


void UCotangentAppSubsystem::DismissConfirmationDialog()
{
	if (ConfirmationDialog)
		ConfirmationDialog->Cancel();
}



#undef LOCTEXT_NAMESPACE