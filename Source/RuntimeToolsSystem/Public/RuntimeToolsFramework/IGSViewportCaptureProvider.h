#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"

#include "IGSViewportCaptureProvider.generated.h"

UINTERFACE(MinimalAPI, NotBlueprintable)
class UGSViewportCaptureProvider : public UInterface
{
	GENERATED_BODY()
};

//! Provider interface for game-thread-safe viewport pixel capture. In non-editor (Game)
//! builds, FViewport::ReadPixels() may only be called from inside
//! UGameViewportClient::Draw() — calling it elsewhere crashes. Tools that need a
//! back-buffer screenshot post a request through this interface; the active
//! UGameViewportClient (which implements the interface) services the request from inside
//! its next Draw() and invokes the callback with the captured pixels.
//!
//! The callback fires on the game thread, from inside Draw(). On failure (no viewport,
//! ReadPixels returned false, etc.) it's invoked with an empty Pixels array and a zero
//! Size — callers should treat that as "capture failed" and bail.
class RUNTIMETOOLSSYSTEM_API IGSViewportCaptureProvider
{
	GENERATED_BODY()
public:
	//! Callback for a serviced capture. Pixels is sized to the actual GPU readback region:
	//! when the caller passed a non-empty ReadRect, Pixels.Num() == ReadRect.Width() *
	//! ReadRect.Height(); otherwise it covers the full viewport. ReadRect describes that
	//! region in viewport-pixel coordinates (origin top-left). ViewportSize is the full
	//! viewport size at capture time — useful for callers that need to map between sub-rect
	//! and viewport space.
	using FViewportCaptureCallback = TFunction<void(const TArray<FColor>& /*Pixels*/,
		FIntRect /*ReadRect*/, FIntPoint /*ViewportSize*/)>;

	//! Queue a one-shot viewport capture. Pass a non-empty ReadRect (Width > 0 and
	//! Height > 0, in viewport pixel coords) to restrict the GPU readback to that sub-rect
	//! — cheap when only a small region is needed (FViewport::ReadPixels scales with the
	//! pixel count it copies back). The default empty rect reads the full viewport.
	//! Multiple in-flight requests are allowed; each gets its own ReadPixels in Draw.
	virtual void RequestViewportCapture(FViewportCaptureCallback Callback,
		FIntRect ReadRect = FIntRect()) = 0;
};
