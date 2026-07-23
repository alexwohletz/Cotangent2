#pragma once

#include "Engine/GameViewportClient.h"

#include "RuntimeToolsFramework/IGSViewportCaptureProvider.h"

#include "GSGameViewportClient.generated.h"

UCLASS(Blueprintable)
class TOOLSFRAMEWORKDEMO_API UGSGameViewportClient : public UGameViewportClient, public IGSViewportCaptureProvider
{
    GENERATED_BODY()

public:
    virtual void Draw(FViewport* InViewport, FCanvas* SceneCanvas) override;

    // IGSViewportCaptureProvider
    virtual void RequestViewportCapture(FViewportCaptureCallback Callback,
        FIntRect ReadRect = FIntRect()) override;

private:
    // Queued capture requests, drained inside Draw() once per render pass. Each request
    // gets its own ReadPixels with its own ReadRect — full-viewport readback is only
    // issued when the caller didn't specify a rect, since restricting the rect cuts the
    // GPU→CPU copy cost proportionally.
    struct FPendingCapture
    {
        FViewportCaptureCallback Callback;
        FIntRect ReadRect;
    };
    TArray<FPendingCapture> PendingCaptureRequests;
};
