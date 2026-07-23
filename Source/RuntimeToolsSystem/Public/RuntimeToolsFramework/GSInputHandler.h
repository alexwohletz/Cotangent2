#pragma once

#include "UObject/Object.h"
#include "Framework/Application/IInputProcessor.h"

#include "GSInputHandler.generated.h"

class FSlateApplication;
class ICursor;
struct FKeyEvent;
class FGSInputProcessor;

UCLASS()
class RUNTIMETOOLSSYSTEM_API UGSInputHandler : public UObject
{
	GENERATED_BODY()
public:
	virtual void Initialize();
	virtual void Shutdown();

	// super gross hack - set this flag if ImGui wants to capture text,
	// so that FGSInputProcessor::HandleKeyDownEvent/HandleKeyUpEvent know
	// to ignore input event (otherwise will forward to hotkey subsystem first)
	static bool ExternalTextCaptureActive;

protected:
	TSharedPtr<FGSInputProcessor> InputProcessor;

};


class FGSInputProcessor : public IInputProcessor
{
public:
	//FImGuiInputProcessor(TSharedRef<class SImGuiWidget> InOwnerWidget);
	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override;
	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override;
	virtual bool HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override;

	//virtual bool HandleMouseMoveEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) { return false; }
	//virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) { return false; }
	//virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) { return false; }
	//virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) { return false; }
	//virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication& SlateApp, const FPointerEvent& InWheelEvent, const FPointerEvent* InGestureEvent) { return false; }

	//virtual bool HandleAnalogInputEvent(FSlateApplication& SlateApp, const FAnalogInputEvent& InAnalogInputEvent) { return false; }
	//virtual bool HandleMotionDetectedEvent(FSlateApplication& SlateApp, const FMotionEvent& MotionEvent) { return false; };

private:
	TWeakPtr<class SImGuiWidget> OwnerWidget;
};



