// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"

#include "FrameTypes.h"
#include "ImageCore.h"

#include "CTFeatureEraserTool.generated.h"

class UWorld;
class UDynamicMeshSO;
class UPreviewMesh;
class UTexture2D;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UGSMaterial;
class FToolDataVisualizer;
class IToolsContextRenderAPI;

namespace UE { namespace Geometry { class FDynamicMesh3; } }


/**
 * Lightweight collection of colored debug lines gathered during a tool recompute and drawn each
 * frame. Points are stored in the source object's local space; the renderer pushes the object
 * transform before calling Draw(), so producers add raw mesh-local coordinates and don't bake in
 * the transform. Used by the Feature Eraser to visualize the ExpMap seed frame and any triangles
 * that fail UV assignment during island flattening.
 */
struct FGSDebugGeometry
{
	struct FLine
	{
		FVector3d A = FVector3d::Zero();
		FVector3d B = FVector3d::Zero();
		FLinearColor Color = FLinearColor::White;
		float Thickness = 1.0f;
	};
	TArray<FLine> Lines;

	void Reset() { Lines.Reset(); }

	void AddLine(const FVector3d& A, const FVector3d& B, const FLinearColor& Color, float Thickness = 1.0f)
	{
		Lines.Add({ A, B, Color, Thickness });
	}

	// Draw all collected lines into Visualizer (caller has already called BeginFrame and pushed any
	// desired transform). Defined in the .cpp so FToolDataVisualizer stays out of this header.
	void Draw(FToolDataVisualizer& Visualizer) const;
};


/** Diffusion inpaint model used to fill the new island's texture region. */
UENUM()
enum class ECTFeatureEraserInfillModel : uint8
{
	/** SD2 inpainting (~865M U-Net, CFG 7.5, 512px), run locally. Commercially usable (OpenRAIL++), prompt-driven. */
	SD2,
	/** FLUX.1 Fill-dev (~12B DiT, guidance-distilled, 512px), run locally. Higher quality but NON-COMMERCIAL. */
	Flux,
	/** Qwen Image Edit inpaint via Fal.ai (remote HTTP; requires an API key). Prompt-driven; output follows the input image. */
	FalQwen,
	/** Google Nano Banana 2 image-edit via Fal.ai (remote HTTP; requires an API key). "Virtual" infill:
	    sends no mask — instead the fill region is painted orange into the source image and a fixed prompt
	    asks the model to erase the orange area. */
	FalNanoBanana,
	/** Bria GenFill inpaint via Fal.ai (remote HTTP; requires an API key). Masked inpaint; prompt-driven. */
	FalBria,
	/** FLUX.1 [pro] Fill inpaint via Fal.ai (remote HTTP; requires an API key). Masked inpaint; prompt-driven. */
	FalFluxProFill,
	/** FLUX.2 Klein 4B image-edit (~4B DiT, 4 steps @ 1024), run locally. Apache-2.0 (commercially usable).
	    Not an inpaint model: like Nano Banana 2 it takes no mask — the fill region is painted orange into
	    the source image and the fixed erase prompt asks the model to fill it from the surrounding context. */
	LocalKlein
};


UCLASS()
class COTANGENTAPPCORE_API UCTFeatureEraserToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override;
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};


UCLASS()
class COTANGENTAPPCORE_API UCTFeatureEraserToolSettings : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Smoothness of the hole-fill surface; larger values produce a flatter, smoother patch */
	UPROPERTY(EditAnywhere, Category = "Hole Fill", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FillSmoothness = 0.2f;

	/** Density of the hole-fill triangulation; larger values produce a finer (denser) fill mesh */
	UPROPERTY(EditAnywhere, Category = "Hole Fill", meta = (ClampMin = "0.25", ClampMax = "4.0"))
	float FillDensity = 1.0f;

	/** Number of normal-smoothing rounds applied before the exponential-map UV flattening */
	UPROPERTY(EditAnywhere, Category = "UV Island", meta = (ClampMin = "0", ClampMax = "50"))
	int NormalSmoothingRounds = 5;

	/** Extra multiplier on the matched UV density of the new island, relative to the existing UVs */
	UPROPERTY(EditAnywhere, Category = "UV Island", meta = (ClampMin = "0.1", ClampMax = "4.0"))
	float UVDensityScale = 1.0f;

	/** Gap, in UV units, left between the existing UV islands and the newly placed island */
	UPROPERTY(EditAnywhere, Category = "UV Island", meta = (ClampMin = "0.0", ClampMax = "0.25"))
	float IslandMargin = 0.02f;

	/** Which diffusion inpaint model to use for Generate Infill. */
	UPROPERTY()
	ECTFeatureEraserInfillModel InfillModel = ECTFeatureEraserInfillModel::LocalKlein;

	/** Text prompt fed to the diffusion inpaint model when Generate Infill runs. */
	UPROPERTY()
	FString PromptText = TEXT("");

	/** Radius of the surrounding texture context captured for inpainting, as a multiple of the
	  * fill region's geodesic radius. The hole sits centered inside a square of this radius. */
	UPROPERTY(EditAnywhere, Category = "Infill", meta = (ClampMin = "1.25", ClampMax = "8.0"))
	float ContextRadiusScale = 3.0f;

	/** Pixels by which the inpaint mask is expanded past the fill region, so the generated fill
	  * blends slightly into the surrounding texture rather than meeting it with a hard edge. */
	UPROPERTY(EditAnywhere, Category = "Infill", meta = (ClampMin = "0", ClampMax = "32"))
	int MaskExpansion = 4;

	/** Distance, in working-image pixels, over which the generated fill is bled outward into the
	  * surrounding kept triangles — including those that live in OTHER UV islands — so the texture
	  * transitions smoothly at the fill boundary instead of meeting the original texture with a hard
	  * seam. A distance field is computed on the fill-region mask; each nearby kept triangle is
	  * re-rasterized into its own texture location and blended toward the (tone-matched) generated
	  * result with a weight that fades from full at the fill edge to zero at this distance. 0 disables. */
	UPROPERTY(EditAnywhere, Category = "Infill", meta = (ClampMin = "0", ClampMax = "128"))
	int TextureBleedDistance = 24;

	/** Tone-match the generated fill to the surrounding texture before compositing. The model
	  * (especially the mask-free Nano Banana edit) re-exposes and white-balances the whole image,
	  * so its fill region lands lighter/shifted vs. the original texture it's pasted next to. When
	  * enabled, each channel's mean and standard deviation are measured over the unchanged context
	  * pixels (original vs. model output) and the fill is remapped to match — correcting both
	  * exposure (mean) and contrast/saturation (spread), in linear space. */
	UPROPERTY(EditAnywhere, Category = "Infill")
	bool bToneMatchInfill = true;

	/** Show a checkerboard-textured overlay of the region exponential-map patch (the surrounding
	  * geometry parameterized for the infill), so the parameterization's UV distortion is visible in
	  * the viewport. The patch is rendered as a separate preview mesh using the patch's expmap UVs. */
	UPROPERTY(EditAnywhere, Category = "Visualization")
	bool bShowExpMapPreview = false;
};


/**
 * Per-triangle correspondence used by the infill composite: a triangle's texture-space UV (in [0,1])
 * and its position in the working (region exponential-map) image, per corner in matching vertex order
 * — so a shared barycentric coordinate maps texture pixels to/from the generated result image.
 */
struct FCTFeatureEraserTriMap
{
	FVector2f TexUV[3];
	FVector2f SDPix[3];
};

/**
 * Fixed inputs of the infill texture composite, cached by GenerateInfill's result callback so the
 * texture can be re-composited cheaply — without re-running generation — whenever a composite-only
 * setting (the texture bleed distance or the tone-match toggle) changes. All members describe the
 * already-generated result; see UCTFeatureEraserTool::RecompositeInfill.
 */
struct FCTInfillCompositeData
{
	bool bValid = false;
	FImage ResultImage;      // generated result, resized to WorkingSize×WorkingSize BGRA8/sRGB
	FImage BaseImage;        // original slot-0 texture (the composite is built on a copy of this)
	FImage SourceImage;      // WorkingSize² source we sent (for the tone-match measurement)
	TArray<uint8> ContextCoverage;                  // WorkingSize² genuine-context mask (tone sample)
	TArray<FCTFeatureEraserTriMap> FillTriMaps;     // new-island fill triangles
	TArray<FCTFeatureEraserTriMap> ContextTriMaps;  // kept triangles in the region (bleed candidates)
	TArray<float> FillDistance;                     // WorkingSize² distance (px) from the fill region
	int WorkingSize = 0;                            // N (working image is N×N)
	int OutWidth = 0, OutHeight = 0;
	int MaskExpansion = 0;                          // dilate radius for the fill island's fringe
};


/**
 * UCTFeatureEraserTool deletes the active triangle selection on a single mesh, smoothly fills
 * the resulting hole, flattens the fill region into a new UV island via a (frame-returning)
 * exponential-map parameterization, allocates UV/texture space for that island next to the
 * existing islands, and fills that texture region with a flat orange color. The full result is
 * computed on tool startup (and on settings changes) and shown in a UPreviewMesh that uses the
 * input mesh's materials. On Accept the new geometry, UVs and painted texture are committed back
 * into the target mesh.
 */
UCLASS()
class COTANGENTAPPCORE_API UCTFeatureEraserTool : public UInteractiveTool
{
	GENERATED_BODY()
public:
	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void OnTick(float DeltaTime) override;
	virtual void Render(IToolsContextRenderAPI* RenderAPI) override;

	virtual bool HasCancel() const override { return true; }
	virtual bool HasAccept() const override { return true; }
	virtual bool CanAccept() const override { return bResultValid; }

	virtual void ResetToDefaults();

	//! Build the inpaint inputs from the current result via a region exponential map around the
	//! fill, dispatch a request to the selected backend, and on the async result composite the
	//! generated pixels into the new island's texture region. SD2/Flux (local UStableDiffusionCppSubsystem)
	//! and Qwen (remote UFalAISubsystem) take a source + white-on-black mask; the Nano Banana 2 path
	//! sends no mask — it paints the fill region orange into the source and asks the model to erase it.
	//! No-op while a request is already in flight or there is no result.
	void GenerateInfill();

	//! True between GenerateInfill() and its result callback. Public so the ToolUI can gate the
	//! Generate button and animate its label while a request is in flight.
	bool bSDInfillInFlight = false;

	//! TEMPORARY mode flag (default true): when set, the tool never paints the orange placeholder
	//! into the new island's texture region. The preview keeps the original texture and an infill
	//! generation is kicked off automatically at startup, so the texture only ever updates once the
	//! generated result returns — the orange intermediate is never shown. Set false to restore the
	//! classic "see orange, then click Generate Infill" flow.
	bool bDeferTextureUntilInfill = false;

	//! Grow the working triangle selection outward by one vertex one-ring, then run an automatic
	//! selection-optimize pass (clip fins / fill ears) before recomputing the preview. Exposed for
	//! the ToolUI's Grow button.
	void GrowSelection();

	//! Shrink the working triangle selection inward by one vertex one-ring, then run the same
	//! automatic optimize pass before recomputing the preview. Exposed for the ToolUI's Shrink button.
	void ShrinkSelection();

	//! True when the working selection is non-empty (used by the ToolUI to gate Grow/Shrink).
	bool HasWorkingSelection() const { return WorkingSelection.Num() > 0; }

public:
	UPROPERTY()
	TObjectPtr<UWorld> TargetWorld;

	UPROPERTY()
	TObjectPtr<UDynamicMeshSO> TargetMeshSO;

	UPROPERTY()
	TObjectPtr<UCTFeatureEraserToolSettings> Settings;

protected:
	UPROPERTY()
	TObjectPtr<UPreviewMesh> PreviewMesh;

	// Live preview texture for the painted slot-0 island, and the MID that samples it.
	UPROPERTY()
	TObjectPtr<UTexture2D> IslandPreviewTexture;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> IslandPreviewMID;

	// Recomputes the full delete/fill/flatten/pack/paint pipeline and refreshes the preview. The
	// debug geometry is reset and repopulated (ExpMap seed frame, failed-UV triangle edges) for the
	// next Render(); pass the tool's DebugGeometry member.
	void RecomputeResult(FGSDebugGeometry& Debug);

	// Debug line-set produced by the most recent RecomputeResult(), drawn each frame in Render().
	FGSDebugGeometry DebugGeometry;

	// Rebuilds IslandPreviewTexture + IslandPreviewMID from ResultBaseColor and re-applies the
	// preview mesh's material set (slot 0 swapped for the MID). Shared by RecomputeResult and the
	// GenerateInfill result callback.
	void UpdateIslandPreviewMaterials();

	// Re-run the texture composite (fill island + outward bleed) from the cached generation result in
	// InfillData, reading the current bleed-distance / tone-match settings. No-op until a result has
	// been generated. Lets those composite-only settings update the visible texture live, with no new
	// generation request. Called by GenerateInfill's callback and by the bleed/tone WatchProperty.
	void RecompositeInfill();

	// Cached fixed inputs from the last successful infill generation; drives RecompositeInfill so the
	// bleed / tone-match settings can re-composite the visible texture without re-generating.
	FCTInfillCompositeData InfillData;

	// Push the cached expmap-patch mesh (ExpMapVisMesh) into ExpMapPreviewMesh with the checkerboard
	// material and set its visibility from Settings->bShowExpMapPreview. No-op until GenerateInfill has
	// built a patch. Called at the end of GenerateInfill and by the bShowExpMapPreview WatchProperty.
	void RefreshExpMapPreview();

	// Separate preview mesh + checkerboard MID for the expmap-patch visualization (the region
	// exponential-map of the surrounding geometry, carrying the patch's expmap UVs).
	UPROPERTY()
	TObjectPtr<UPreviewMesh> ExpMapPreviewMesh;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> ExpMapCheckerMaterial;

	// Patch mesh (region triangles + expmap UVs), rebuilt by GenerateInfill. Held so the visualization
	// toggle can show/hide it without recomputing the parameterization.
	TSharedPtr<UE::Geometry::FDynamicMesh3> ExpMapVisMesh;

	// Show the edited PreviewMesh and hide the original TargetMeshSO. In deferred mode the preview
	// starts hidden (the unedited original stays on screen) and this is called once the first infill
	// result lands, so the user only ever sees the finished result. Idempotent / harmless in the
	// non-deferred flow, where the preview is already visible.
	void RevealPreview();

	// Working triangle selection (indices into the target mesh), captured from the SO at Setup and
	// then mutated by Grow/Shrink. RecomputeResult deletes/fills this set. Original-mesh index space.
	TArray<int32> WorkingSelection;

	// Shared implementation behind GrowSelection/ShrinkSelection: one-ring expand/contract on the
	// target mesh, an automatic optimize pass, then RecomputeResult() if the set changed.
	void GrowShrinkWorkingSelection(bool bGrow);

	// --- Result of the most recent RecomputeResult(), held for Accept ---
	bool bResultValid = false;
	TSharedPtr<UE::Geometry::FDynamicMesh3> ResultMesh;
	// Triangles of ResultMesh that make up the hole-fill / new UV island.
	TArray<int32> ResultFillTris;
	// Painted BaseColor image for material slot 0 (BGRA8/sRGB). Empty if no slot-0 GSMaterial.
	FImage ResultBaseColor;
	bool bHasResultBaseColor = false;
	// Exponential-map seed frame used to flatten the new island (kept for downstream texture work).
	UE::Geometry::FFrame3d IslandFrame;
};
