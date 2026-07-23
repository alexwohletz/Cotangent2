#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "Mechanics/MechanicInterfaces.h"
#include "ToolContextInterfaces.h"

#include "Utility/CameraUtils.h"

#include "ImageCore.h"

#include "CTMeshSegmentTool.generated.h"

class UWorld;
class UDynamicMeshSO;
class UPreviewMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTexture2D;
struct FSam3Mask;


//! Capture downsample factor. Numeric value IS the divisor, so the implementation
//! can use (int)Downsample directly when trimming/box-averaging.
UENUM()
enum class ECTMeshSegmentDownsample : uint8
{
	None = 1,
	Half = 2,
	Quarter = 4,
};


//! How a segment result combines with the current SelectedTriangles. Replace is the
//! default for the main Segment button; Add / Subtract are used by the explicit
//! "Add" / "Subtract" buttons once an initial selection exists.
enum class ECTSegmentEditMode : uint8
{
	Replace,
	Add,
	Subtract
};


UENUM()
enum class ECTMeshSegmentMode : uint8
{
	// Free-form text prompt routed to SAM3_Full via the PCS path.
	Prompt = 0,
	// Click-drag rectangle on the captured plane, routed to SAM21_HieraTiny via PVS+box.
	Bounds = 1,
	// Streaming tracker (auto): capture cropped to the framing-guide square, fed to SAM2
	// BeginSession; view-direction changes >20° re-capture and PropagateFrame.
	StreamAuto = 2,
	// Streaming tracker (manual): same BeginSession/PropagateFrame infrastructure as Auto,
	// but PropagateFrame is only submitted when the user clicks "Add Capture". Useful when
	// the user wants explicit control over which views feed the tracker.
	StreamManual = 3,
};

inline bool IsAnyStreamMode(ECTMeshSegmentMode M)
{
	return M == ECTMeshSegmentMode::StreamAuto || M == ECTMeshSegmentMode::StreamManual;
}


//! Tracker-capable models for Stream mode. Mirrors the relevant subset of ESam3Model
//! that BeginSession accepts. SAM3_Full is intentionally omitted — for tracking it
//! loads the same visual encoder as SAM3_Visual but with a 1.7 GB text head that the
//! visual track path never uses.
UENUM()
enum class ECTStreamModel : uint8
{
	// ~75 MB, fastest GPU tracker.
	SAM21_HieraTiny = 0,
	// ~946 MB f16; SAM 3 visual encoder. Maps to ESam3Model::SAM3_Visual internally.
	SAM3 = 1,
	// ~27 MB f16; RepViT — designed to run on CPU.
	EdgeTAM = 3,
};


UCLASS()
class COTANGENTAPPCORE_API UCTMeshSegmentToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY()
	ECTMeshSegmentMode MainMode = ECTMeshSegmentMode::Prompt;

	UPROPERTY()
	FString Prompt = TEXT("");

	UPROPERTY()
	ECTMeshSegmentDownsample Downsample = ECTMeshSegmentDownsample::Half;

	//! Model used when starting a Stream-mode session. Only read by OnStreamBegin —
	//! changing this while a session is live has no effect until the next session.
	UPROPERTY()
	ECTStreamModel StreamModel = ECTStreamModel::SAM21_HieraTiny;

	//! Debug/visualization toggle: when true the floating quad showing the captured
	//! viewport (and overlaid mask tint after Segment) is visible. Off by default —
	//! the quad is only useful for inspecting what the model saw.
	UPROPERTY()
	bool bShowCapturePlane = false;

	//! Minimum detection confidence for Prompt-mode (SAM3 PCS) results. Sent to the
	//! Sam3Cpp plugin as FSam3SegmentOptions::ScoreThreshold; applied as a plugin-side
	//! post-filter after native inference, so tweaking this re-runs only the filter,
	//! not the model. Unused in Bounds / Stream modes.
	UPROPERTY()
	float MinConfidence = 0.5f;
};


UCLASS()
class COTANGENTAPPCORE_API UCTMeshSegmentToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};


//! One predicted mask retained on the tool: the Gray8 mask image (W*H bytes, 0 or 255)
//! and the detection-confidence score from the SAM3 PCS path.
struct FCTMeshSegmentMask
{
	FImage Image;
	float Score = 0.0f;
};


//! Snapshot of the view + cropping params used to produce one stream-mode capture. Carried
//! through the async pipeline so the SAM result callback can project mesh points back into
//! the captured-frame pixel space even though many frames may have elapsed since capture.
struct FCTStreamCaptureContext
{
	GS::FViewProjectionInfo ViewInfo;
	int LeftTrim = 0;	// viewport X of the captured region (framing-rect origin)
	int TopTrim = 0;	// viewport Y of the captured region
	int DownsampleK = 1;	// combined K_cap × K_user from CaptureStreamFrame
	int FrameW = 0;
	int FrameH = 0;
};


//! A positive- or negative-prompt point anchored to a triangle on the mesh surface (in
//! mesh-local coordinates), with the triangle normal recorded so we can reject the marker
//! at draw / segment time when the surface has rotated to be nearly edge-on or backfacing.
struct FCTMeshSegmentMarker
{
	FVector3d LocalPos = FVector3d::ZeroVector;
	FVector3d LocalNormal = FVector3d::UnitZ();
};


UCLASS()
class COTANGENTAPPCORE_API UCTMeshSegmentTool : public UInteractiveTool,
	public IHoverBehaviorTarget, public IClickBehaviorTarget, public IClickDragBehaviorTarget,
	public IBehaviorRegistrar
{
	GENERATED_BODY()
public:
	UCTMeshSegmentTool();

	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void Render(IToolsContextRenderAPI* RenderAPI) override;
	virtual void DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI) override;
	virtual void OnTick(float DeltaTime) override;
	virtual void ResetToDefaults();

	// IClickBehaviorTarget
	virtual FInputRayHit IsHitByClick(const FInputDeviceRay& ClickPos) override;
	virtual void OnClicked(const FInputDeviceRay& ClickPos) override;

	// IClickDragBehaviorTarget
	virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay& PressPos) override;
	virtual void OnClickPress(const FInputDeviceRay& PressPos) override;
	virtual void OnClickDrag(const FInputDeviceRay& DragPos) override;
	virtual void OnClickRelease(const FInputDeviceRay& ReleasePos) override;
	virtual void OnTerminateDragSequence() override;
	virtual void OnUpdateModifierState(int ModifierID, bool bIsOn) override;

	// IHoverBehaviorTarget — implemented only so the UMouseHoverBehavior we register in
	// Setup keeps modifier state fresh on the click/drag target. We never actually act on
	// hover, so all handlers are no-ops.
	virtual FInputRayHit BeginHoverSequenceHitTest(const FInputDeviceRay&) override { return FInputRayHit(); }
	virtual void OnBeginHover(const FInputDeviceRay&) override {}
	virtual bool OnUpdateHover(const FInputDeviceRay&) override { return true; }
	virtual void OnEndHover() override {}

	// IBehaviorRegistrar
	virtual void RegisterInputBehavior(UInputBehavior* Behavior, void* Source) { AddInputBehavior(Behavior, Source); }

	//! Build the captured-image data + (if enabled) the floating debug quad from the
	//! supplied viewport back-buffer pixels. Pixels are passed in from the
	//! IGSViewportCaptureProvider callback — ReadPixels itself must run inside
	//! UGameViewportClient::Draw() to be safe in game builds. Returns false if the buffer
	//! is empty / undersized or any setup step fails; in that case CapturedFinalW/H are
	//! left unchanged.
	bool OnCapture(const TArray<FColor>& Pixels, FIntPoint ViewportSize);

	//! Project all mesh vertices that lie in front of the camera to viewport-pixel
	//! coordinates, take the 2D AABB, expand by a small margin (and union with the user
	//! drag-rect in Bounds mode so the SAM seed box stays inside the crop), and clamp
	//! to [0..FullW] × [0..FullH]. Result is the crop region OnCapture uses instead of
	//! the full viewport. Returns false (and OutMin/Max are unset) if the mesh is
	//! missing, behind the camera, or projects to a degenerate rect — caller should
	//! fall back to a full-viewport capture in that case.
	bool ComputeMeshCropRect(int FullW, int FullH,
		int& OutMinX, int& OutMinY, int& OutMaxX, int& OutMaxY) const;
	//! Kick off a segment in Replace mode — the SAM result replaces SelectedTriangles wholesale.
	void OnSegment();
	//! Kick off a segment whose result unions into SelectedTriangles (preserves existing tris).
	void OnSegmentAdd();
	//! Kick off a segment whose result is subtracted from SelectedTriangles.
	void OnSegmentSubtract();
	void OnClear();

	//! Wipe the positive + negative marker lists. Backs the "Clear Markers" button in the
	//! ToolUI; leaves the rect, captured image, and selection alone.
	void OnClearMarkers();

	//! Called by the undo/redo command change object. Replaces SelectedTriangles with the
	//! contents of NewSelection and re-syncs the SO. Public so the file-local command
	//! change class can invoke it via the tool pointer in Apply/Revert.
	void RestoreSelectionFromUndo(const TArray<int>& NewSelection);

	//! Build a triangle selection from the most recent mask(s). For each triangle, samples
	//! 7 points (3 vertices, 3 edge midpoints, centroid); raycasts each against the mesh's
	//! own AABB tree to reject hidden points; for visible ones, bilinear-samples the mask
	//! at the projected image-pixel position. Triangles whose summed sample value is at
	//! or above MaskSelectionThreshold are added to SelectedTriangles, which is then synced
	//! to the SO for visualization. Replaces the prior selection wholesale.
	void OnSelectFromMask();

	//! Reduce SelectedTriangles to its largest connected component (by triangle count),
	//! discarding triangles in smaller selected islands. No-op if the selection is empty
	//! or already a single connected piece.
	void OnFilterToLargestComponent();

	//! Find connected components of the non-selected portion of the mesh that (a) touch
	//! the current selection across at least one edge and (b) have a triangle count
	//! strictly less than 25% of the current selection's triangle count, and add those
	//! components to the selection. Intended to absorb small holes/islands left inside
	//! a SAM-derived mask without growing into large adjacent surfaces.
	void OnFillSmallHoles();

	//! Start a streaming tracker session. Captures the contents of the current screenspace
	//! drag-rect, opens a Sam3 session, and writes the frame-0 composite to C:\scratch\.
	void OnStreamBegin();
	//! End the streaming tracker session. Calls Sam3 CloseSession and resets stream state.
	void OnStreamDone();
	//! Capture the current view and submit it as the next PropagateFrame for the live
	//! tracker session. Used by StreamManual's "Add Capture" button; no-op unless a session
	//! is active and not already mid-propagate.
	void OnStreamAddCapture();

	//! True between RequestSegment() and its result callback. Public so the ToolUI can
	//! show in-progress feedback and gate the Segment button against duplicate enqueues.
	bool bSegmenting = false;

	//! Stream mode session state — public so the ToolUI can drive button enable/visible.
	//! Holds an FSam3SessionId (which is `using = int32`) — kept as raw int32 here to
	//! avoid pulling the Sam3Cpp include into the public API. -1 == InvalidSam3SessionId.
	int32 StreamSessionId = -1;
	//! True after BeginSession init has succeeded (cleared on Done / failure).
	bool bStreamSessionActive = false;
	//! True between PropagateFrame submit and its callback. Prevents flooding the worker
	//! and gates further view-change-driven captures until the previous frame settles.
	bool bStreamPropagating = false;

public:
	UPROPERTY()
	TObjectPtr<UWorld> TargetWorld;

	UPROPERTY()
	TObjectPtr<UDynamicMeshSO> TargetMeshSO;

	UPROPERTY()
	TObjectPtr<UCTMeshSegmentToolSettings> Settings;

	//! UPreviewMesh holding the captured-screenshot quad. Created lazily on the first
	//! OnCapture; reused (its mesh / override material is updated in place) on subsequent
	//! captures. Cleaned up in Shutdown.
	UPROPERTY()
	TObjectPtr<UPreviewMesh> CapturedQuadMesh;

	//! Parent material loaded from /Game/CotanContent/M_MaskedStamp_BaseColor in Setup.
	//! Used to spawn CapturedMID; must expose a Texture2D parameter named "BaseColor".
	UPROPERTY()
	TObjectPtr<UMaterialInterface> CapturedSourceMaterial;

	//! MID created from CapturedSourceMaterial; its BaseColor parameter is bound to
	//! CapturedTexture and applied as the CapturedQuadMesh override material.
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> CapturedMID;

	//! Transient GPU texture mirroring the latest viewport screenshot. Replaced on each
	//! OnCapture (the previous instance is left to GC).
	UPROPERTY()
	TObjectPtr<UTexture2D> CapturedTexture;

	//! CPU-side mirror of the latest captured viewport (BGRA8 / sRGB). OnSegment
	//! mutates this in-place to apply the red mask tint, then re-uploads to CapturedTexture.
	FImage CapturedImage;

	//! Untinted snapshot of CapturedImage taken at OnCapture time. OnSegment passes this
	//! to the SAM model (so the model never sees prior tint passes) and uses it to reset
	//! CapturedImage before applying a new tint, so successive Segment runs don't stack.
	FImage OriginalCapturedImage;

	//! Most-recent SAM3 result. Replaced wholesale on each successful OnSegment run;
	//! cleared on failure / no-results.
	TArray<FCTMeshSegmentMask> Masks;

	//! Counts from the most-recent segment request, for ToolUI display. Both -1 before
	//! any Segment/Add/Subtract has run; otherwise LastKept == Masks.Num() at the time
	//! of the callback and LastFiltered is the plugin's PCS score-filter drop count.
	int32 LastSegmentKeptMaskCount = -1;
	int32 LastSegmentFilteredMaskCount = -1;

	//! Triangle IDs currently considered "selected" by this tool. Source of truth — the
	//! TargetMeshSO's ElementSelection is treated as a downstream visualization that gets
	//! re-synced from this set whenever it changes or when selection rendering is rebuilt
	//! after a capture-time disable/enable cycle. Persisted across captures and segment
	//! runs; wiped by OnClear and refreshed wholesale by OnSelectFromMask.
	TSet<int> SelectedTriangles;

	//! Snapshot of the SO's element selection at Setup time — i.e., the actual scene
	//! selection before this tool started writing to the SO as a visualizer. Used at
	//! Shutdown to reset the SO back to that pre-tool state so the final ApplySelectionEdit
	//! records a clean "pre-tool → final" diff onto the scene undo stack.
	TArray<int> InitialSceneSelection;

	//! Threshold (out of a max of 7) for summed mask samples per triangle. Triangles
	//! whose visible-point sample sum is >= this value are selected.
	float MaskSelectionThreshold = 4.0f;

	//! Pre-trim viewport dimensions and post-trim/downsample texture dimensions, recorded
	//! by OnCapture so the ToolUI can display them. Both are 0 before the first capture.
	int CapturedFullW = 0;
	int CapturedFullH = 0;
	int CapturedFinalW = 0;
	int CapturedFinalH = 0;

	//! Affine mapping from full-viewport pixel (X, Y) → captured-image pixel:
	//!     X_capt = (X - CapturedLeftTrim) / CapturedDownsampleK
	//!     Y_capt = (Y - CapturedTopTrim)  / CapturedDownsampleK
	//! Stored at OnCapture time so OnSelectFromMask can project mesh points → mask pixels
	//! using exactly the same mapping the screenshot pipeline used.
	int CapturedLeftTrim = 0;
	int CapturedTopTrim = 0;
	int CapturedDownsampleK = 1;

	//! Snapshot of LastViewInfo at OnCapture time. WorldToPixel on this gives a position
	//! in the original viewport rectangle, which is then mapped to captured-image coords
	//! via the trim/downsample affine above.
	GS::FViewProjectionInfo CapturedViewInfo;

	//! Update the debug capture-plane's world transform to track the current camera.
	//! Placed at a fixed small distance in front of the camera (just past the near clip
	//! plane) so it stays in view regardless of camera motion. No-op if the quad mesh
	//! doesn't exist or no camera state has been seen yet. Called from OnCapture (after
	//! the quad is built) and from Render() every frame while the plane is visible.
	void UpdateCapturedQuadTransform();

	//! Fixed camera-space distance for the debug capture plane (see
	//! UpdateCapturedQuadTransform). Small enough to sit just past the near clip plane;
	//! the quad's apparent screen size is independent of this value.
	static const double CapturedQuadDistance;

	//! User drag-rect in viewport-pixel coordinates. Used by both Bounds (as the SAM2 box,
	//! transformed into captured-image space at Segment time) and Stream (as the frame-0
	//! initial-box). In Stream mode the captured image is the framing-guide square, NOT
	//! this rect. RectStartPx is the press point, RectEndPx the current/release point.
	//! bHaveRect is true once a release has happened with a non-zero-area rect;
	//! bIsDrawingRect tracks the active drag state for DrawHUD.
	FVector2f RectStartPx = FVector2f(0, 0);
	FVector2f RectEndPx = FVector2f(0, 0);
	bool bHaveRect = false;
	bool bIsDrawingRect = false;

	//! Bounds-mode positive/negative point prompts anchored to the mesh in mesh-local
	//! coordinates. Added via Shift+click (positive) and Ctrl+click (negative); only added
	//! when the click ray actually hits a triangle (off-mesh clicks are dropped). At draw
	//! and Segment time each marker is re-projected to viewport pixels through the active
	//! ViewInfo with visibility/front-facing/occlusion checks; markers that fail those
	//! tests are skipped but not removed. Cleared on mode change, OnClear, and OnClearMarkers.
	TArray<FCTMeshSegmentMarker> PositiveMarkers;
	TArray<FCTMeshSegmentMarker> NegativeMarkers;

	//! Live modifier state, updated by OnUpdateModifierState. Consulted by IsHitByClick to
	//! decide whether a press should become a click (point-add) or a drag (rect).
	bool bShiftDown = false;
	bool bCtrlDown = false;

	//! Stream-mode capture-frame count. Used to name C:\scratch\AAA_CapturedFrame_<N>.png
	//! and AAA_Segmented_<N>.png on each session frame; reset to 0 at every OnStreamBegin.
	int32 StreamFrameIndex = 0;

	//! Camera Forward direction at the most recent successful stream capture. Render()
	//! triggers PropagateFrame when the angle between this and the current Forward
	//! exceeds 20 degrees.
	FVector StreamLastCaptureForward = FVector::ZeroVector;

	//! Camera Forward at OnStreamBegin time. Used by DrawHUD to hide the seed-rect once
	//! the user starts rotating — at that point the rect's screenspace position no longer
	//! corresponds to where the tracked object is on screen.
	FVector StreamSessionStartForward = FVector::ZeroVector;

	//! Number of frames to suppress tool drawing (HUD + render visualizers) around a
	//! stream-mode capture, so the captured image is clean of the seed-rect / framing
	//! guide. The actual ReadPixels happens on frame index StreamCaptureExecuteAtFrame
	//! within this window. Tunable per-instance — defaults are intentional safety margin.
	int32 StreamCaptureSuppressFrames = 5;
	int32 StreamCaptureExecuteAtFrame = 3;	// 0-based; "4th tick" of the suppression window

	//! True iff a deferred stream-mode capture is in progress (drawing suppressed).
	//! Render() and DrawHUD() check this and skip all tool overlays while set.
	bool IsStreamCaptureSuppressingDrawing() const { return StreamCaptureFrameCounter >= 0; }

protected:
	//! Mode applied by OnSelectFromMask to the next Segment result. Set by BeginSegmentRequest
	//! immediately before kicking off the suppressed capture; left untouched on the failure
	//! paths because every entry point sets it before use.
	ECTSegmentEditMode PendingEditMode = ECTSegmentEditMode::Replace;

	//! Shared body of OnSegment / OnSegmentAdd / OnSegmentSubtract. Sets PendingEditMode,
	//! validates mode-specific prereqs, then opens a suppressed capture that runs SAM and
	//! routes the result back through OnSelectFromMask.
	void BeginSegmentRequest(ECTSegmentEditMode Mode);

	//! Captured each frame in Render() so OnCapture (called from a UI button) can build
	//! the screenshot quad in front of the live camera without needing the IToolsContextRenderAPI.
	GS::FViewProjectionInfo LastViewInfo;
	FViewCameraState CameraState;
	bool bHaveCameraState = false;

	//! Downsample the supplied ReadRect-sized pixel buffer (longest dim → <= 1024, then by
	//! Settings->Downsample) and emit it as an FImage suitable for Sam3 BeginSession /
	//! PropagateFrame. ReadRect MUST be the framing-guide square in viewport coords (the
	//! caller passes it as the ReadPixels sub-rect, so the buffer is already cropped to it
	//! when this runs). The user's drag-rect is NOT used here — it's used separately as
	//! the SAM2 initial-box on frame 0. ViewportSize is the full viewport at capture time;
	//! we don't currently need it inside this function but it's threaded through for
	//! consistency with the IGSViewportCaptureProvider callback. OutCtx is filled with
	//! viewport-space framing/downsample params; ViewInfo is filled by the caller. Returns
	//! false if the buffer is unusable or the result would be empty after downsampling.
	bool CaptureStreamFrame(const TArray<FColor>& Pixels, FIntRect ReadRect, FIntPoint ViewportSize,
		FImage& OutFrame, FCTStreamCaptureContext& OutCtx) const;

	//! Write the raw capture (exactly what was sent to the model) to disk for debug:
	//! C:\scratch\AAA_CapturedFrame_<idx>.png.
	void SaveStreamDebugCapture(const FImage& Capture, int32 Index) const;

	//! Composite a Gray8 mask over an FImage capture and save it to disk for debug:
	//! C:\scratch\AAA_Segmented_<idx>.png. Used by the stream-mode session callbacks.
	void SaveStreamDebugComposite(const FImage& Capture, const FSam3Mask* Mask, int32 Index) const;

	//! Generic deferred-capture trampoline. Suppresses tool HUD drawing + selection
	//! overlay + debug plane for StreamCaptureSuppressFrames ticks, then on tick
	//! StreamCaptureExecuteAtFrame invokes OnExecute (which is responsible for doing
	//! the actual ReadPixels + downstream work). Used by both the cropped Stream-mode
	//! capture path and the full-viewport capture path that drives OnSegment.
	//!
	//! bKeepSelectionVisible: when true the secondary-buffer selection overlay is
	//! left rendered through the suppression window — the captured back buffer then
	//! includes the orange selection tint, which the mask-seed Stream-start path uses
	//! to derive an InitialMask from the current SelectedTriangles. Defaults to false
	//! (the normal Segment / propagate path wants a clean back buffer).
	void BeginSuppressedCapture(TFunction<void()> OnExecute, bool bKeepSelectionVisible = false);

	//! Cancel any in-flight suppressed-capture window. Restores selection rendering
	//! and plane visibility, drops the pending action, and clears bSegmenting so the
	//! UI doesn't get stuck in "Computing…". No-op if no window is active.
	void AbortPendingCapture();

	//! Schedule a stream-mode capture: thin wrapper over BeginSuppressedCapture that
	//! reads the framing-rect crop on the execute tick and forwards it to OnComplete.
	//! bKeepSelectionVisible forwards to BeginSuppressedCapture (see above).
	void RequestStreamCapture(TFunction<void(const FImage&, const FCTStreamCaptureContext&)> OnComplete,
		bool bKeepSelectionVisible = false);

	//! Frame counter for the deferred capture window; -1 idle, else 0..StreamCaptureSuppressFrames-1.
	int32 StreamCaptureFrameCounter = -1;
	//! Pending action fired on tick StreamCaptureExecuteAtFrame, after the back buffer
	//! has had several tool-suppressed frames to render clean.
	TFunction<void()> CapturePendingAction;
	//! Mirrors the bKeepSelectionVisible flag from BeginSuppressedCapture so OnTick
	//! and AbortPendingCapture can skip the EnableSelectionAfterCapture restore (the
	//! mask-seed Stream-start path never disabled it in the first place).
	bool bCaptureKeptSelectionVisible = false;

	//! Shared core for OnSelectFromMask and the stream-mode selection-append paths. Walks
	//! all triangles, runs the 7-point visibility + bilinear-sample test against the
	//! provided masks (max across them), and adds triangles passing the threshold to
	//! OutSelection. Caller decides whether OutSelection starts empty (replace semantics)
	//! or pre-populated (append).
	void ComputeSelectionFromMasks(
		TArrayView<const FImage* const> SampleMasks,
		const GS::FViewProjectionInfo& ViewInfo,
		int LeftTrim, int TopTrim, int DownsampleK,
		int FrameW, int FrameH,
		TSet<int>& InOutSelection);

	// Pre-allocated working buffers for ComputeSelectionFromMasks. Sized once in Setup()
	// from the mesh's MaxVertexID/MaxEdgeID/MaxTriangleID — this tool doesn't modify the
	// mesh, so the sizes are stable for the tool's lifetime. ParallelFor inside Compute
	// writes disjoint indices, so the arrays need no locking. Vertex/Edge sample arrays
	// don't need clearing between calls (every valid index is overwritten, and invalid
	// indices are never read), but SelectFlags accumulates per-call results so it's
	// zeroed at the start of each Compute call.
	TArray<float> VertexSamples;
	TArray<float> EdgeSamples;
	TArray<uint8> SelectFlags;

	//! Append-update SelectedTriangles from a single SAM session/propagate mask. Run from
	//! BeginSession / PropagateFrame result callbacks; uses the captured frame's context
	//! (taken when the frame was read, not when the result arrives).
	void ApplyStreamMaskToSelection(const FSam3Mask& Mask, const FCTStreamCaptureContext& Ctx);

	//! Shared core for the auto (Render-driven, view-rotation) and manual ("Add Capture"
	//! button) stream-propagate paths. Marks bStreamPropagating, opens a suppressed
	//! capture, and on the execute tick submits PropagateFrame and routes the result back
	//! into the selection. Caller is responsible for the gating checks (session active,
	//! not already propagating, etc.).
	void RequestStreamPropagate();

	//! Push SelectedTriangles into TargetMeshSO's ElementSelection. Replaces whatever the
	//! SO had — the tool is the source of truth. Called after any SelectedTriangles edit
	//! and after re-enabling selection rendering post-capture.
	void SyncSelectionToSO();

	//! Selection-visualization toggles around a capture: the captured viewport must not
	//! contain the selection overlay (which is rendered via secondary triangle buffers on
	//! the DMC). EnableAfterCapture re-enables and re-syncs from SelectedTriangles.
	void DisableSelectionForCapture();
	void EnableSelectionAfterCapture();

	//! Snapshot the current SelectedTriangles as a sorted TArray<int>. Sorting makes the
	//! before/after comparison in EmitSelectionChange order-independent (TSet has no
	//! guaranteed iteration order).
	TArray<int> SnapshotSelection() const;

	//! If Before differs from After AND we're in Prompt/Bounds mode (Stream mode selection
	//! changes don't go onto the undo stack), wrap them in a command change and emit it
	//! via ToolManager so undo/redo restores the selection set.
	void EmitSelectionChange(TArray<int>&& Before, TArray<int>&& After, const FText& Description);
};
