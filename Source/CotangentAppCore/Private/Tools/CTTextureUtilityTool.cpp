#include "Tools/CTTextureUtilityTool.h"

#include "InteractiveToolManager.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"

#include "Operators/CTAutoUVOp.h"
#include "Tools/CTToolUtils.h"
#include "Tools/GSToolUtils.h"
#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "Changes/MeshReplacementChange.h"
#include "GSToolsSystem.h"

#include "Components/DynamicMeshComponent.h"
#include "UObject/StrongObjectPtr.h"
#include "ImageCore.h"


using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTTextureUtilityTool"


namespace
{
	// Bounds for the size dropdowns. Bump MaxTextureSize if/when content needs larger BaseColors.
	constexpr int32 MinTextureSize = 64;
	constexpr int32 MaxTextureSize = 8192;

	// Full set of standard square sizes offered for Resize, smallest to largest.
	TArray<int32> ComputeStandardSizes()
	{
		TArray<int32> Sizes;
		for (int32 S = MinTextureSize; S <= MaxTextureSize; S *= 2) {
			Sizes.Add(S);
		}
		return Sizes;
	}

	// Standard sizes strictly larger than the current texture - the candidates for Expand.
	TArray<int32> ComputeExpandSizes(int CurrentSize)
	{
		TArray<int32> Sizes;
		for (int32 S = MinTextureSize; S <= MaxTextureSize; S *= 2) {
			if (S > CurrentSize) Sizes.Add(S);
		}
		return Sizes;
	}

	// Build a NewW x NewH FImage seeded with FillColor, then memcpy the source pixels into the
	// (0,0)-anchored lower-left rect of the destination so UV-aligned content is preserved at the
	// same texel coordinates. The source is converted to BGRA8 sRGB first because that's also
	// the destination format - both keeps the row-copy a single memcpy and matches what the
	// runtime texture-edit tools use for live painting.
	FImage CreateExpandedImage(const FImage& OldImg, int NewW, int NewH, FColor FillColor)
	{
		FImage Src;
		const FImage* SrcPtr = &OldImg;
		if (OldImg.Format != ERawImageFormat::BGRA8 || OldImg.GammaSpace != EGammaSpace::sRGB) {
			OldImg.CopyTo(Src, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			SrcPtr = &Src;
		}

		const int W_old = SrcPtr->GetWidth();
		const int H_old = SrcPtr->GetHeight();

		FImage NewImg;
		NewImg.Init(NewW, NewH, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		FColor* DstPx = (FColor*)NewImg.RawData.GetData();
		const int64 NumDstPx = (int64)NewW * (int64)NewH;
		for (int64 i = 0; i < NumDstPx; ++i) DstPx[i] = FillColor;

		if (W_old > 0 && H_old > 0) {
			const FColor* SrcPx = (const FColor*)SrcPtr->RawData.GetData();
			const int CopyW = FMath::Min(W_old, NewW);
			const int CopyH = FMath::Min(H_old, NewH);
			for (int y = 0; y < CopyH; ++y) {
				FMemory::Memcpy(&DstPx[(int64)y * NewW],
					&SrcPx[(int64)y * W_old],
					(int64)CopyW * sizeof(FColor));
			}
		}
		return NewImg;
	}

	FImage CreateBlankImage(int W, int H, FColor FillColor)
	{
		FImage Img;
		Img.Init(W, H, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		FColor* Px = (FColor*)Img.RawData.GetData();
		const int64 N = (int64)W * (int64)H;
		for (int64 i = 0; i < N; ++i) Px[i] = FillColor;
		return Img;
	}

	// Copy OldImg (converting to BGRA8/sRGB if needed) and overwrite every texel's alpha byte,
	// leaving RGB untouched. Used by the Set Alpha operation.
	FImage CreateImageWithSetAlpha(const FImage& OldImg, uint8 AlphaByte)
	{
		FImage Img;
		if (OldImg.Format != ERawImageFormat::BGRA8 || OldImg.GammaSpace != EGammaSpace::sRGB) {
			OldImg.CopyTo(Img, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		}
		else {
			Img = OldImg;
		}
		FColor* Px = (FColor*)Img.RawData.GetData();
		const int64 N = (int64)Img.GetWidth() * (int64)Img.GetHeight();
		for (int64 i = 0; i < N; ++i) Px[i].A = AlphaByte;
		return Img;
	}

	// Two-phase UV remap on the primary UV overlay:
	//   1. Snapshot the existing element IDs; optionally invoke FCTAutoUVOp in unset-only mode
	//      to fill in any triangles missing UVs (this appends new elements to the overlay).
	//   2. Scale every pre-existing element by (Sx, Sy) - that puts the original UV islands into
	//      the lower-left corner of the larger UV space they now share with the expanded texture.
	//   3. Take the bbox of just the newly-appended elements and fit-to-rect them into the
	//      "right strip" [Sx, 1] x [0, 1], which is the unallocated region of the new texture.
	// The trivial right-strip pack is good enough for the first cut; a real bin-packer can drop
	// in here later without changing the rest of the tool.
	void RemapUVsForExpansion(FDynamicMesh3& EditMesh, double Sx, double Sy, bool bAutoUVUnset)
	{
		// Compact upfront so the pre-AutoUV element-ID snapshot below stays valid - CTAutoUVOp
		// also compacts internally, and that renumbering would otherwise invalidate the snapshot.
		if (!EditMesh.IsCompact()) {
			EditMesh.CompactInPlace();
		}
		if (!EditMesh.HasAttributes()) EditMesh.EnableAttributes();
		FDynamicMeshUVOverlay* UVOverlay = EditMesh.Attributes()->PrimaryUV();
		if (!UVOverlay) return;

		TSet<int32> ExistingElems;
		ExistingElems.Reserve(UVOverlay->ElementCount());
		for (int EID : UVOverlay->ElementIndicesItr())
			ExistingElems.Add(EID);

		bool bRanAutoUV = false;
		if (bAutoUVUnset) {
			bool bHasUnset = false;
			for (int TID : EditMesh.TriangleIndicesItr()) {
				if (!UVOverlay->IsSetTriangle(TID)) { bHasUnset = true; break; }
			}
			if (bHasUnset) {
				// CTAutoUVOp::CalculateResultInPlace runs the patch-based generator on connected
				// components of unset triangles, leaving existing UVs alone. Default knobs match
				// CTAutoUVTool's defaults; we don't re-expose them here to keep this tool atomic.
				FCTAutoUVOp Op;
				Op.bRegenerateUnsetOnly = true;
				Op.CalculateResultInPlace(EditMesh, nullptr);
				bRanAutoUV = true;
			}
		}

		FVector2f NewMin( FLT_MAX,  FLT_MAX);
		FVector2f NewMax(-FLT_MAX, -FLT_MAX);
		TArray<int> NewElems;
		if (bRanAutoUV) {
			NewElems.Reserve(FMath::Max(0, UVOverlay->ElementCount() - ExistingElems.Num()));
			for (int EID : UVOverlay->ElementIndicesItr()) {
				if (ExistingElems.Contains(EID)) continue;
				FVector2f UV = UVOverlay->GetElement(EID);
				NewMin.X = FMath::Min(NewMin.X, UV.X);
				NewMin.Y = FMath::Min(NewMin.Y, UV.Y);
				NewMax.X = FMath::Max(NewMax.X, UV.X);
				NewMax.Y = FMath::Max(NewMax.Y, UV.Y);
				NewElems.Add(EID);
			}
		}

		for (int EID : ExistingElems) {
			if (!UVOverlay->IsElement(EID)) continue;
			FVector2f UV = UVOverlay->GetElement(EID);
			UV.X = (float)((double)UV.X * Sx);
			UV.Y = (float)((double)UV.Y * Sy);
			UVOverlay->SetElement(EID, UV);
		}

		if (bRanAutoUV && NewElems.Num() > 0) {
			const float Margin = 0.005f;
			const float TargetMinX = (float)Sx + Margin;
			const float TargetMaxX = 1.0f - Margin;
			const float TargetMinY = Margin;
			const float TargetMaxY = 1.0f - Margin;
			const float TargetW = TargetMaxX - TargetMinX;
			const float TargetH = TargetMaxY - TargetMinY;
			if (TargetW > 0.0f && TargetH > 0.0f) {
				const float BoxW = FMath::Max(NewMax.X - NewMin.X, 1e-6f);
				const float BoxH = FMath::Max(NewMax.Y - NewMin.Y, 1e-6f);
				const float Scale = FMath::Min(TargetW / BoxW, TargetH / BoxH);
				for (int EID : NewElems) {
					if (!UVOverlay->IsElement(EID)) continue;
					FVector2f UV = UVOverlay->GetElement(EID);
					UV.X = TargetMinX + (UV.X - NewMin.X) * Scale;
					UV.Y = TargetMinY + (UV.Y - NewMin.Y) * Scale;
					UVOverlay->SetElement(EID, UV);
				}
			}
		}
	}
}


/**
 * Records a before/after FImage snapshot of a UGSMaterial's BaseColor. Targets the GSMaterial
 * directly (not the tool), so the change survives past tool exit - a post-tool undo restores the
 * original image, redo re-applies the resized one. Refresh the shared cached MID on either edge
 * so all live references update.
 */
class FCTTextureUtility_GSMaterialBaseColorChange : public FToolCommandChange
{
public:
	FImage Before;
	FImage After;

	virtual void Apply(UObject* Object) override
	{
		if (UGSMaterial* GSMat = Cast<UGSMaterial>(Object)) {
			GSMat->BaseColor = After;
			UGSSceneSubsystem::Get()->RefreshMaterialInstance(GSMat);
		}
	}

	virtual void Revert(UObject* Object) override
	{
		if (UGSMaterial* GSMat = Cast<UGSMaterial>(Object)) {
			GSMat->BaseColor = Before;
			UGSSceneSubsystem::Get()->RefreshMaterialInstance(GSMat);
		}
	}

	virtual FString ToString() const override { return TEXT("FCTTextureUtility_GSMaterialBaseColorChange"); }
};


/**
 * Records assignment of a new UGSMaterialSet onto the target SO (or reverting to the previous,
 * possibly-null one). The Strong refs keep the UObjects alive across the undo stack even when
 * neither edge of the change has them referenced from the live scene graph.
 */
class FCTTextureUtility_SetMaterialSetChange : public FToolCommandChange
{
public:
	TStrongObjectPtr<UGSMaterialSet> Before;
	TStrongObjectPtr<UGSMaterialSet> After;

	virtual void Apply(UObject* Object) override
	{
		if (UDynamicMeshSO* SO = Cast<UDynamicMeshSO>(Object))
			SO->SetMaterialSet(After.Get());
	}

	virtual void Revert(UObject* Object) override
	{
		if (UDynamicMeshSO* SO = Cast<UDynamicMeshSO>(Object))
			SO->SetMaterialSet(Before.Get());
	}

	virtual FString ToString() const override { return TEXT("FCTTextureUtility_SetMaterialSetChange"); }
};


bool UCTTextureUtilityToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return (GS::GetSingleTargetMeshSO() != nullptr);
}

UInteractiveTool* UCTTextureUtilityToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTTextureUtilityTool* NewTool = NewObject<UCTTextureUtilityTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->TargetMeshSO = GS::GetSingleTargetMeshSO();
	return NewTool;
}


UCTTextureUtilityTool::UCTTextureUtilityTool()
{
	UInteractiveTool::SetToolDisplayName(LOCTEXT("ToolName", "Texture Utility"));
}


bool UCTTextureUtilityTool::RefreshCurrentTextureSize()
{
	// Read the current BaseColor size from slot 0 if there is a MaterialSet. We deliberately
	// operate on slot 0 only - the UV overlay is shared across slots, so scaling its UVs already
	// reflects on every slot's rendering; only the slot-0 *texture* gets edited here.
	int NewW = 0;
	int NewH = 0;
	if (UGSMaterialSet* MatSet = TargetMeshSO->GetMaterialSet()) {
		if (MatSet->Materials.IsValidIndex(0) && MatSet->Materials[0]) {
			const FImage& Img = MatSet->Materials[0]->BaseColor;
			NewW = Img.GetWidth();
			NewH = Img.GetHeight();
		}
	}

	const bool bChanged = (NewW != CurrentTextureWidth) || (NewH != CurrentTextureHeight);
	CurrentTextureWidth  = NewW;
	CurrentTextureHeight = NewH;
	return bChanged;
}


void UCTTextureUtilityTool::RecomputeExpandSizes()
{
	// Use max(W,H) when deciding what counts as "larger" so non-square sources still produce a
	// sensible list of square Expand target sizes.
	const int CurMax = FMath::Max(CurrentTextureWidth, CurrentTextureHeight);
	ExpandSizes = ComputeExpandSizes(CurMax);
	if (Settings && ExpandSizes.Num() > 0 && !ExpandSizes.Contains(Settings->ExpandTextureSize)) {
		Settings->ExpandTextureSize = ExpandSizes[0];
	}
}


void UCTTextureUtilityTool::Setup()
{
	UInteractiveTool::Setup();

	if (!ensure(TargetMeshSO)) return;

	RefreshCurrentTextureSize();

	// Expand offers standard sizes larger than the current texture; Resize offers the full list.
	const int CurMax = FMath::Max(CurrentTextureWidth, CurrentTextureHeight);
	ExpandSizes = ComputeExpandSizes(CurMax);
	ResizeSizes = ComputeStandardSizes();

	bHasUnsetUVs = false;
	TargetMeshSO->ProcessMesh([this](const FDynamicMesh3& SrcMesh) {
		if (!SrcMesh.HasAttributes()) return;
		const FDynamicMeshUVOverlay* SrcUV = SrcMesh.Attributes()->PrimaryUV();
		if (!SrcUV) return;
		for (int TID : SrcMesh.TriangleIndicesItr()) {
			if (!SrcUV->IsSetTriangle(TID)) { bHasUnsetUVs = true; break; }
		}
	});

	Settings = NewObject<UCTTextureUtilityToolSettings>(this);
	Settings->RestoreProperties(this);
	if (ExpandSizes.Num() > 0 && !ExpandSizes.Contains(Settings->ExpandTextureSize)) {
		Settings->ExpandTextureSize = ExpandSizes[0];
	}
	if (!ResizeSizes.Contains(Settings->ResizeTextureSize)) {
		Settings->ResizeTextureSize = (CurMax > 0) ? CurMax : 1024;
	}
	if (!bHasUnsetUVs) {
		Settings->bAutoUVUnsetTriangles = false;
	}
	AddToolPropertySource(Settings);

	GetToolManager()->DisplayMessage(
		LOCTEXT("ToolMessage", "Expand enlarges the texture canvas (UVs shift into the lower-left); Resize resamples the whole texture to a new resolution. Press Apply to update the model."),
		EToolMessageLevel::UserNotification);
}


void UCTTextureUtilityTool::OnTick(float DeltaTime)
{
	if (!TargetMeshSO) return;

	// The texture can change underneath the tool without going through ApplyTextureOperation - most
	// notably undo/redo, which the tool never sees directly. Detect that here and resync the cached
	// size so the live "Current" label is correct and the Expand dropdown (which reads ExpandSizes
	// every frame) re-offers the now-valid larger sizes.
	if (RefreshCurrentTextureSize()) {
		RecomputeExpandSizes();
	}
}


void UCTTextureUtilityTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
	if (ExpandSizes.Num() > 0 && !ExpandSizes.Contains(Settings->ExpandTextureSize))
		Settings->ExpandTextureSize = ExpandSizes[0];
	if (!ResizeSizes.Contains(Settings->ResizeTextureSize))
		Settings->ResizeTextureSize = 1024;
	if (!bHasUnsetUVs)
		Settings->bAutoUVUnsetTriangles = false;
}


bool UCTTextureUtilityTool::CanApply() const
{
	if (Settings == nullptr || TargetMeshSO == nullptr)
		return false;

	switch (Settings->Operation)
	{
		case ECTTextureUtilityOperation::Expand:
		{
			// Expand needs a strictly-larger target (or no current texture, i.e. the allocation path).
			const int CurMax = FMath::Max(CurrentTextureWidth, CurrentTextureHeight);
			return (CurMax == 0) || (Settings->ExpandTextureSize > CurMax);
		}
		case ECTTextureUtilityOperation::Resize:
			// Resize is valid whenever it would actually change the image dimensions.
			return (CurrentTextureWidth != Settings->ResizeTextureSize)
				|| (CurrentTextureHeight != Settings->ResizeTextureSize);

		case ECTTextureUtilityOperation::Clear:
		case ECTTextureUtilityOperation::SetAlpha:
			// Both operate in-place on the existing texels, so they need an existing texture.
			return (CurrentTextureWidth > 0) && (CurrentTextureHeight > 0);

		default:
			return false;
	}
}


void UCTTextureUtilityTool::ApplyTextureOperation()
{
	if (!TargetMeshSO || !Settings || !CanApply())
		return;

	const bool bExpand = (Settings->Operation == ECTTextureUtilityOperation::Expand);
	const int OldW = CurrentTextureWidth;
	const int OldH = CurrentTextureHeight;
	const int NewSize = bExpand ? Settings->ExpandTextureSize : Settings->ResizeTextureSize;
	const bool bHasSource = (OldW > 0 && OldH > 0);

	UGSMaterialSet* OldMatSet = TargetMeshSO->GetMaterialSet();
	UGSMaterialSet* WorkMatSet = OldMatSet;
	UGSMaterial*    ActiveMat  = nullptr;
	bool bCreatedNewMatSet = false;

	if (WorkMatSet && WorkMatSet->Materials.IsValidIndex(0) && WorkMatSet->Materials[0]) {
		ActiveMat = WorkMatSet->Materials[0];
	}
	else {
		// No usable GSMaterial; allocate a new MaterialSet with one GSMaterial. Both become the
		// change record's "After" state so undo can drop them and redo can restore them - the
		// strong-ptr in FCTTextureUtility_SetMaterialSetChange keeps them alive when they're not
		// currently attached to the SO.
		WorkMatSet = NewObject<UGSMaterialSet>(TargetMeshSO);
		ActiveMat = NewObject<UGSMaterial>(WorkMatSet);
		WorkMatSet->Materials.Add(ActiveMat);
		bCreatedNewMatSet = true;
	}

	// Build the new BaseColor image per operation:
	//  - Expand:   keep pixels at the same texel coords (lower-left of a larger, white canvas).
	//  - Resize:   resample the whole image (gamma-aware) to the new resolution.
	//  - Clear:    flat-fill with FillColor RGB + FillAlpha (alpha from the slider, not the picker's
	//              alpha component), at the current size.
	//  - SetAlpha: keep RGB, overwrite every texel's alpha with FillAlpha.
	// Expand/Resize with no source texture just allocate a blank target-sized image; Clear/SetAlpha
	// are gated by CanApply to require an existing texture.
	const FColor White = FColor::White;
	FImage NewImage;
	switch (Settings->Operation)
	{
		case ECTTextureUtilityOperation::Expand:
			NewImage = bHasSource
				? CreateExpandedImage(ActiveMat->BaseColor, NewSize, NewSize, White)
				: CreateBlankImage(NewSize, NewSize, White);
			break;

		case ECTTextureUtilityOperation::Resize:
			if (bHasSource)
				FImageCore::ResizeImageAllocDest(ActiveMat->BaseColor, NewImage,
					NewSize, NewSize, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			else
				NewImage = CreateBlankImage(NewSize, NewSize, White);
			break;

		case ECTTextureUtilityOperation::Clear:
		{
			const FColor FillC = FLinearColor(Settings->FillColor.R, Settings->FillColor.G,
				Settings->FillColor.B, Settings->FillAlpha).ToFColor(/*bSRGB=*/true);
			NewImage = CreateBlankImage(OldW, OldH, FillC);
			break;
		}

		case ECTTextureUtilityOperation::SetAlpha:
		{
			const uint8 AlphaByte = (uint8)FMath::Clamp(FMath::RoundToInt(Settings->FillAlpha * 255.0f), 0, 255);
			NewImage = CreateImageWithSetAlpha(ActiveMat->BaseColor, AlphaByte);
			break;
		}
	}

	// Expand scales existing UVs into the lower-left of the larger texture; per-axis handles the
	// non-square case. Resize leaves UVs alone (Sx=Sy unused).
	const double Sx = (bExpand && OldW > 0) ? ((double)OldW / (double)NewSize) : 1.0;
	const double Sy = (bExpand && OldH > 0) ? ((double)OldH / (double)NewSize) : 1.0;

	GS::BeginChanges(LOCTEXT("TextureUtility", "Texture Utility"));

	if (bExpand)
	{
		if (TargetMeshSO->HasCurrentElementSelection()) {
			auto SelectionChange = TargetMeshSO->ClearCurrentElementSelection();
			if (SelectionChange.IsValid())
				GS::AddChange(TargetMeshSO, MoveTemp(SelectionChange),
					LOCTEXT("ClearSelection", "Clear Selection"), false);
		}

		// Mesh edit: scale existing UVs into the lower-left, optionally AutoUV unset tris and
		// pack them into the right-strip unallocated region.
		TargetMeshSO->EditMesh([&](FDynamicMesh3& EditMesh) {
			TSharedPtr<FDynamicMesh3> Before = MakeShared<FDynamicMesh3>(EditMesh);
			RemapUVsForExpansion(EditMesh, Sx, Sy, Settings->bAutoUVUnsetTriangles);
			TSharedPtr<FDynamicMesh3> After = MakeShared<FDynamicMesh3>(EditMesh);

			UDynamicMeshComponent* TargetObj = TargetMeshSO->GetMeshComponent();
			TUniquePtr<FMeshReplacementChange> Change = MakeUnique<FMeshReplacementChange>(Before, After);
			GS::AddChange(TargetObj, MoveTemp(Change),
				LOCTEXT("TextureUtilityMesh", "Texture Utility (UVs)"), true);
		});
	}

	// Attach the new MaterialSet (alloc case) and record an undo entry so the SO returns to its
	// original (null or pre-existing) MatSet on revert.
	if (bCreatedNewMatSet) {
		TargetMeshSO->SetMaterialSet(WorkMatSet);

		TUniquePtr<FCTTextureUtility_SetMaterialSetChange> MatSetChange =
			MakeUnique<FCTTextureUtility_SetMaterialSetChange>();
		MatSetChange->Before = TStrongObjectPtr<UGSMaterialSet>(OldMatSet);
		MatSetChange->After  = TStrongObjectPtr<UGSMaterialSet>(WorkMatSet);
		GS::AddChange(TargetMeshSO, MoveTemp(MatSetChange),
			LOCTEXT("TextureUtilityMatSet", "Texture Utility (MaterialSet)"), true);
	}

	// Swap in the new image and record the before/after for undo. MoveTemp on Before leaves the
	// source FImage empty - safe because we immediately overwrite BaseColor.
	FImage OldImage = MoveTemp(ActiveMat->BaseColor);
	ActiveMat->BaseColor = MoveTemp(NewImage);
	UGSSceneSubsystem::Get()->RefreshMaterialInstance(ActiveMat);

	TUniquePtr<FCTTextureUtility_GSMaterialBaseColorChange> ImgChange =
		MakeUnique<FCTTextureUtility_GSMaterialBaseColorChange>();
	ImgChange->Before = MoveTemp(OldImage);
	ImgChange->After  = ActiveMat->BaseColor;    // copy so redo can re-apply
	GS::AddChange(ActiveMat, MoveTemp(ImgChange),
		LOCTEXT("TextureUtilityImage", "Texture Utility (Image)"), true);

	GS::EndChanges();

	// Reflect the new size so the "Current" label updates and a second Apply sees fresh state -
	// including recomputing the Expand list (the dropdown reads it live).
	RefreshCurrentTextureSize();
	RecomputeExpandSizes();

	FText DoneMsg;
	switch (Settings->Operation)
	{
		case ECTTextureUtilityOperation::Expand:   DoneMsg = LOCTEXT("ExpandedMsg", "Texture expanded."); break;
		case ECTTextureUtilityOperation::Resize:   DoneMsg = LOCTEXT("ResizedMsg",  "Texture resized."); break;
		case ECTTextureUtilityOperation::Clear:    DoneMsg = LOCTEXT("ClearedMsg",  "Texture cleared."); break;
		case ECTTextureUtilityOperation::SetAlpha: DoneMsg = LOCTEXT("AlphaSetMsg", "Alpha channel set."); break;
	}
	GetToolManager()->DisplayMessage(DoneMsg, EToolMessageLevel::UserNotification);
}


void UCTTextureUtilityTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings) Settings->SaveProperties(this);

	// Complete-style tool: all edits were applied immediately by ApplyTextureOperation (each with
	// its own undo transaction), so there is nothing to commit or roll back here.
	UInteractiveTool::Shutdown(ShutdownType);
}


#undef LOCTEXT_NAMESPACE
