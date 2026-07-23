#include "GSGameViewportClient.h"

#include "UnrealClient.h"


void UGSGameViewportClient::RequestViewportCapture(FViewportCaptureCallback Callback, FIntRect ReadRect)
{
    if (Callback) {
        PendingCaptureRequests.Add({MoveTemp(Callback), ReadRect});
    }
}


void UGSGameViewportClient::Draw(FViewport* InViewport, FCanvas* SceneCanvas)
{
    // Let the engine perform its standard drawing first so the back buffer reflects
    // this frame's rendered scene before we ReadPixels.
    Super::Draw(InViewport, SceneCanvas);

    if (PendingCaptureRequests.Num() == 0) return;

    // Drain everything that was queued before this Draw. New requests added by callbacks
    // (re-entry) stay in PendingCaptureRequests and will be serviced on the NEXT Draw —
    // they shouldn't read the same back buffer.
    TArray<FPendingCapture> ToInvoke = MoveTemp(PendingCaptureRequests);
    PendingCaptureRequests.Reset();

    const FIntPoint ViewportSize = InViewport ? InViewport->GetSizeXY() : FIntPoint(0, 0);
    const FIntRect FullViewport(0, 0, ViewportSize.X, ViewportSize.Y);

    for (FPendingCapture& Req : ToInvoke) {
        // Coerce the requested rect: an empty rect (Width<=0 or Height<=0) means "full
        // viewport"; otherwise clip into the viewport so off-edge / oversized rects can't
        // crash ReadPixels. The clipped rect is what we report back through the callback.
        FIntRect Rect = Req.ReadRect;
        if (Rect.Width() <= 0 || Rect.Height() <= 0) {
            Rect = FullViewport;
        } else {
            Rect.Clip(FullViewport);
        }

        TArray<FColor> Pixels;
        if (InViewport && Rect.Width() > 0 && Rect.Height() > 0) {
            if (!InViewport->ReadPixels(Pixels, FReadSurfaceDataFlags(), Rect)) {
                Pixels.Reset();
            }
        }
        Req.Callback(Pixels, Rect, ViewportSize);
    }
}
