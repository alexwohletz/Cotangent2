#include "RuntimeToolsFramework/GSInputHandler.h"

#include "Framework/Application/SlateApplication.h"
#include "RuntimeToolsFramework/GSHotkeySubsystem.h"

#include "ImGuiModule.h"
#include "imgui.h"


bool UGSInputHandler::ExternalTextCaptureActive = false;


void UGSInputHandler::Initialize()
{
	InputProcessor = MakeShared<FGSInputProcessor>();
	//FSlateApplication::Get().RegisterInputPreProcessor(InputProcessor, ModuleManager->GetSettings().GetInputProcessorPriority());
	FSlateApplication::Get().RegisterInputPreProcessor(InputProcessor, EInputPreProcessorType::PreGame);
}


void UGSInputHandler::Shutdown()
{
	FSlateApplication::Get().UnregisterInputPreProcessor(InputProcessor);
}




void FGSInputProcessor::Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor)
{
}

bool FGSInputProcessor::HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent)
{
	if (UGSInputHandler::ExternalTextCaptureActive) {
		return false;
	}

	if (UGSHotkeySubsystem::Get()->TryHandleKeyDownEvent(SlateApp, InKeyEvent))
		return true;
	return false;
}

bool FGSInputProcessor::HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent)
{
	if (UGSInputHandler::ExternalTextCaptureActive) {
		return false;
	}

	if (UGSHotkeySubsystem::Get()->TryHandleKeyUpEvent(SlateApp, InKeyEvent))
		return true;
	return false;
}