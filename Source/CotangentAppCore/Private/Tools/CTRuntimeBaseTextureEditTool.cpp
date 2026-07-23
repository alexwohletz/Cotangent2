#include "Tools/CTRuntimeBaseTextureEditTool.h"
#include "InteractiveToolManager.h"

#include "CotangentAppSubsystem.h"
#include "PreviewMesh.h"
#include "GSToolsSystem.h"
#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"
#include "MeshScene/GSSceneSubsystem.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "TriangleTypes.h"

#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "Rendering/Texture2DResource.h"
#include "RHICommandList.h"
#include "ImageCore.h"


using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "UCTRuntimeBaseTextureEditTool"


/**
 * Records a before/after FImage snapshot of a UGSMaterial's BaseColor. Targets the GSMaterial
 * directly (not the tool), so the change survives past tool exit — post-tool undo will revert
 * the painted pixels back to the source material's pre-commit state, and redo reapplies them.
 * Refresh the shared cached MID on either edge so all live references update.
 */
class FCTRuntime_GSMaterialBaseColorChange : public FToolCommandChange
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

	virtual FString ToString() const override { return TEXT("FCTRuntime_GSMaterialBaseColorChange"); }
};


/**
 * Records the slot-index transition between active GSMaterials. Image state is recorded
 * separately by FCTRuntime_GSMaterialBaseColorChange (emitted by CommitActivePaintToSourceMaterial),
 * so this change only needs to drive the active-slot bookkeeping. Targets the tool, so it
 * expires once the tool exits — that's fine, because by then the GSMaterial-targeted changes
 * are what carry painted state across undo.
 */
class FCTRuntime_MaterialSwitchChange : public FToolCommandChange
{
public:
	int OldIndex = -1;
	int NewIndex = -1;

	virtual void Apply(UObject* Object) override
	{
		if (UCTRuntimeBaseTextureEditTool* Tool = Cast<UCTRuntimeBaseTextureEditTool>(Object))
			Tool->SetActiveSourceMaterialIndex(NewIndex, /*bEmitChange=*/false);
	}

	virtual void Revert(UObject* Object) override
	{
		if (UCTRuntimeBaseTextureEditTool* Tool = Cast<UCTRuntimeBaseTextureEditTool>(Object))
			Tool->SetActiveSourceMaterialIndex(OldIndex, /*bEmitChange=*/false);
	}

	virtual FString ToString() const override { return TEXT("FCTRuntime_MaterialSwitchChange"); }
};


void UCTRuntimeBaseTextureEditTool::Setup()
{
	UInteractiveTool::Setup();

	if (!TargetMesh || !TargetWorld) {
		GetToolManager()->DisplayMessage(LOCTEXT("MissingTarget", "Texture Edit Tool requires a target mesh."), EToolMessageLevel::UserError);
		return;
	}

	FTransform InitialTransform = TargetMesh->GetTransform();
	TargetTransform = InitialTransform;

	PreviewMesh = NewObject<UPreviewMesh>(this);
	PreviewMesh->CreateInWorld(TargetWorld, InitialTransform);
	PreviewMesh->bBuildSpatialDataStructure = true;
	PreviewMesh->ReplaceMesh(TargetMesh->GetMeshCopy());
	GS::ConfigurePreviewMeshForToolSystem(PreviewMesh, false);

	// enable selection highlight if material supports it
	PreviewMesh->GetRootComponent()->SetCustomPrimitiveDataFloat(0, 1.0f);

	if (SourceGSMaterials.Num() == 0) {
		// SourceMaterial fallback path: no GSMaterial slots, single material on the preview.
		ActiveSourceMaterialIndex = -1;
	}
	else {
		ActiveSourceMaterialIndex = FMath::Clamp(ActiveSourceMaterialIndex, 0, SourceGSMaterials.Num() - 1);
	}

	InitializeActivePaintTexture();
	InitializeActivePaintMaterial();
	RefreshPreviewMeshMaterials();

	if (bActivePaintTextureValid) {
		OnActiveTargetTextureInitialized();
	}

	TargetMesh->SetVisible(false);
}


UGSMaterial* UCTRuntimeBaseTextureEditTool::GetActiveSourceGSMaterial() const
{
	if (ActiveSourceMaterialIndex < 0 || ActiveSourceMaterialIndex >= SourceGSMaterials.Num())
		return nullptr;
	return SourceGSMaterials[ActiveSourceMaterialIndex];
}


void UCTRuntimeBaseTextureEditTool::SetActiveSourceMaterialIndex(int NewIndex, bool bEmitChange)
{
	if (SourceGSMaterials.Num() == 0)
		return;
	if (NewIndex < 0 || NewIndex >= SourceGSMaterials.Num())
		return;
	if (NewIndex == ActiveSourceMaterialIndex)
		return;

	OnPreActiveSourceMaterialChanging();

	const int OldIndex = ActiveSourceMaterialIndex;
	UGSMaterial* OldGSMat = (SourceGSMaterials.IsValidIndex(OldIndex)) ? SourceGSMaterials[OldIndex] : nullptr;

	// Wrap the commit + slot-switch in a single transaction so that one undo press reverts
	// both the BaseColor change and the active-slot transition. CommitActivePaintToSourceMaterial
	// emits its own GSMaterial-targeted change; the MatSwitchChange below is appended into the
	// same open transaction.
	if (bEmitChange) {
		GS::BeginChanges(LOCTEXT("MaterialSwitchTransaction", "Switch Active Material"));
	}

	// Persist the painted state into the outgoing GSMaterial's BaseColor so subsequent
	// re-activations of this slot see the painted pixels rather than the original image.
	CommitActivePaintToSourceMaterial(bEmitChange);

	// Release the outgoing live MID. Non-active slot MIDs are owned by UGSSceneSubsystem
	// (CreateMaterialInstance is a get-or-create) and don't need releasing here.
	if (ActivePaintMaterial) {
		UGSSceneSubsystem::Get()->DestroyDerivedMaterial(ActivePaintMaterial);
		ActivePaintMaterial = nullptr;
	}
	ActivePaintTexture = nullptr;
	TextureColorBuffer4b.Reset();
	bActivePaintTextureValid = false;

	ActiveSourceMaterialIndex = NewIndex;

	InitializeActivePaintTexture();
	InitializeActivePaintMaterial();
	RefreshPreviewMeshMaterials();

	if (bActivePaintTextureValid) {
		OnActiveTargetTextureInitialized();
	}

	if (bEmitChange && OldGSMat) {
		TUniquePtr<FCTRuntime_MaterialSwitchChange> MatChange = MakeUnique<FCTRuntime_MaterialSwitchChange>();
		MatChange->OldIndex = OldIndex;
		MatChange->NewIndex = NewIndex;
		GetToolManager()->EmitObjectChange(this, MoveTemp(MatChange),
			LOCTEXT("MaterialSwitchChange", "Switch Active Material"));
	}

	if (bEmitChange) {
		GS::EndChanges();
	}

	OnActiveSourceMaterialChanged.Broadcast();
}


void UCTRuntimeBaseTextureEditTool::CommitActivePaintToSourceMaterial(bool bEmitChange)
{
	UGSMaterial* GSMat = GetActiveSourceGSMaterial();
	if (!GSMat) return;
	if (!bActivePaintTextureValid) return;
	if (PaintTextureWidth <= 0 || PaintTextureHeight <= 0) return;

	// If the buffer hasn't been touched since it was loaded (or since the last commit), the
	// current BaseColor already matches it. Skip the byte copy and the change emit so we
	// don't bloat the undo stack with no-op entries when the user just cycles slots.
	if (!bActivePaintBufferDirty) return;

	const int64 NumPixels = (int64)PaintTextureWidth * (int64)PaintTextureHeight;
	if (TextureColorBuffer4b.Num() < NumPixels) return;

	// Move the existing BaseColor out as the change record's "Before" snapshot — cheap, since
	// FImage's TArray64 backing supports move. After the move, GSMat->BaseColor is empty and
	// we Init() it fresh with the painted buffer's contents.
	FImage Before = MoveTemp(GSMat->BaseColor);

	GSMat->BaseColor.Init(PaintTextureWidth, PaintTextureHeight, ERawImageFormat::BGRA8,
		bIsSRGB ? EGammaSpace::sRGB : EGammaSpace::Linear);
	FMemory::Memcpy(GSMat->BaseColor.RawData.GetData(),
		TextureColorBuffer4b.GetData(), NumPixels * sizeof(FColor));

	// Push the updated BaseColor onto the shared MID held by the SceneSubsystem so any other
	// references (the underlying DynamicMeshSO, non-active slots in our preview) pick up the
	// painted pixels.
	UGSSceneSubsystem::Get()->RefreshMaterialInstance(GSMat);

	bActivePaintBufferDirty = false;

	if (bEmitChange) {
		TUniquePtr<FCTRuntime_GSMaterialBaseColorChange> Change = MakeUnique<FCTRuntime_GSMaterialBaseColorChange>();
		Change->Before = MoveTemp(Before);
		Change->After = GSMat->BaseColor;   // copy: needed so redo can re-apply
		GS::AddChange(GSMat, MoveTemp(Change),
			LOCTEXT("GSMaterialBaseColorChange", "Paint Texture"),
			/*bIsSceneModificationChange=*/true);
	}
}


void UCTRuntimeBaseTextureEditTool::InitializeActivePaintTexture()
{
	UGSMaterial* ActiveGSMat = GetActiveSourceGSMaterial();
	const bool bUseGSMaterialImage = ActiveGSMat
		&& ActiveGSMat->BaseColor.GetWidth() > 0
		&& ActiveGSMat->BaseColor.GetHeight() > 0;

	if (bUseGSMaterialImage)
	{
		const FImage& BaseColor = ActiveGSMat->BaseColor;
		const FImage* UploadImage = &BaseColor;
		FImage Converted;
		if (BaseColor.Format != ERawImageFormat::BGRA8 || BaseColor.GammaSpace != EGammaSpace::sRGB) {
			BaseColor.CopyTo(Converted, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			UploadImage = &Converted;
		}

		PaintTextureWidth = (int)UploadImage->GetWidth();
		PaintTextureHeight = (int)UploadImage->GetHeight();
		bIsSRGB = true;

		const int64 NumPixels = (int64)PaintTextureWidth * (int64)PaintTextureHeight;
		TextureColorBuffer4b.SetNumUninitialized(NumPixels);
		FMemory::Memcpy(TextureColorBuffer4b.GetData(), UploadImage->RawData.GetData(), NumPixels * sizeof(FColor));
	}
	else
	{
		PaintTextureWidth = FMath::Max(1, InitialTextureWidth);
		PaintTextureHeight = FMath::Max(1, InitialTextureHeight);
		bIsSRGB = bInitialSRGB;

		const int64 NumPixels = (int64)PaintTextureWidth * (int64)PaintTextureHeight;
		TextureColorBuffer4b.Init(InitialFillColor, NumPixels);
	}

	const int64 NumPixels = (int64)PaintTextureWidth * (int64)PaintTextureHeight;
	ActivePaintTexture = UTexture2D::CreateTransient(PaintTextureWidth, PaintTextureHeight, PF_B8G8R8A8);
	if (!ActivePaintTexture) {
		bActivePaintTextureValid = false;
		return;
	}
	ActivePaintTexture->SRGB = bIsSRGB ? 1 : 0;
	ActivePaintTexture->Filter = TF_Default;
	ActivePaintTexture->AddressX = TA_Wrap;
	ActivePaintTexture->AddressY = TA_Wrap;
	ActivePaintTexture->NeverStream = true;

	{
		FTexture2DMipMap& Mip = ActivePaintTexture->GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, TextureColorBuffer4b.GetData(), NumPixels * sizeof(FColor));
		Mip.BulkData.Unlock();
	}
	ActivePaintTexture->UpdateResource();

	// Buffer was just (re)loaded from BaseColor (or filled with InitialFillColor); it is now
	// in sync with the source state, so any subsequent commit can short-circuit until a
	// stroke marks the buffer dirty again.
	bActivePaintBufferDirty = false;
}


void UCTRuntimeBaseTextureEditTool::InitializeActivePaintMaterial()
{
	if (!ActivePaintTexture) {
		bActivePaintTextureValid = false;
		return;
	}

	UGSMaterial* ActiveGSMat = GetActiveSourceGSMaterial();
	if (ActiveGSMat)
	{
		ActivePaintMaterial = UGSSceneSubsystem::Get()->CreateDerivedMaterial(ActiveGSMat);
		if (!ActivePaintMaterial) {
			UE_LOG(LogTemp, Warning, TEXT("UCTRuntimeBaseTextureEditTool: CreateDerivedMaterial failed; paint preview will not be visible."));
			bActivePaintTextureValid = false;
			return;
		}
		// Override the BaseColor texture (which CreateDerivedMaterial bound to a copy of
		// the GSMaterial's image) with the live paint texture owned by this tool.
		ActivePaintMaterial->SetTextureParameterValue(SourceTextureParamName, ActivePaintTexture);
	}
	else
	{
		if (!SourceMaterial) {
			UE_LOG(LogTemp, Warning, TEXT("UCTRuntimeBaseTextureEditTool: no SourceMaterial supplied; paint preview will not be visible."));
			bActivePaintTextureValid = false;
			return;
		}
		ActivePaintMaterial = UMaterialInstanceDynamic::Create(SourceMaterial, this);
		ActivePaintMaterial->SetTextureParameterValue(SourceTextureParamName, ActivePaintTexture);
	}

	bActivePaintTextureValid = true;
}


void UCTRuntimeBaseTextureEditTool::RefreshPreviewMeshMaterials()
{
	if (!PreviewMesh)
		return;

	const int32 NumGSMats = SourceGSMaterials.Num();
	if (NumGSMats == 0)
	{
		// Fallback path: single live MID covers all slots (matches the legacy behavior).
		if (ActivePaintMaterial)
			PreviewMesh->SetMaterial(ActivePaintMaterial);
		return;
	}

	UMaterialInterface* DefaultMat = UMaterial::GetDefaultMaterial(MD_Surface);
	TArray<UMaterialInterface*> Mats;
	Mats.SetNum(NumGSMats);
	for (int32 k = 0; k < NumGSMats; ++k)
	{
		if (k == ActiveSourceMaterialIndex && ActivePaintMaterial)
		{
			Mats[k] = ActivePaintMaterial;
			continue;
		}
		UGSMaterial* GSMat = SourceGSMaterials[k];
		UMaterialInterface* Mat = (GSMat != nullptr)
			? UGSSceneSubsystem::Get()->CreateMaterialInstance(GSMat)
			: nullptr;
		Mats[k] = (Mat != nullptr) ? Mat : DefaultMat;
	}
	PreviewMesh->SetMaterials(Mats);
}


void UCTRuntimeBaseTextureEditTool::Shutdown(EToolShutdownType ShutdownType)
{
	// If the cancel-confirmation dialog is still up (e.g. the tool is being shut down by some
	// other path while it's open), withdraw it so it doesn't linger and fire on a dead tool.
	if (bCancelConfirmActive)
	{
		if (UCotangentAppSubsystem* App = UCotangentAppSubsystem::Get())
			App->DismissConfirmationDialog();
		bCancelConfirmActive = false;
	}

	// On accept, persist the active slot's painted buffer into its GSMaterial. Earlier slots
	// were already committed when the user switched away from them. On cancel we leave the
	// final in-progress slot's edits behind, but previously-committed slots remain — the
	// runtime tool framework's undo stack is what unwinds those.
	if (ShutdownType != EToolShutdownType::Cancel) {
		GS::BeginChanges(LOCTEXT("AcceptCommit", "Commit Texture Paint"));
		CommitActivePaintToSourceMaterial(/*bEmitChange=*/true);
		GS::EndChanges();
	}

	if (PreviewMesh) {
		PreviewMesh->Disconnect();
		PreviewMesh = nullptr;
	}

	if (TargetMesh) {
		TargetMesh->SetVisible(true);
	}

	if (ActivePaintMaterial && GetActiveSourceGSMaterial()) {
		UGSSceneSubsystem::Get()->DestroyDerivedMaterial(ActivePaintMaterial);
	}
	ActivePaintMaterial = nullptr;
	ActivePaintTexture = nullptr;
	TextureColorBuffer4b.Reset();
	bActivePaintTextureValid = false;

	UInteractiveTool::Shutdown(ShutdownType);
}


void UCTRuntimeBaseTextureEditTool::OnTick(float DeltaTime)
{
}


void UCTRuntimeBaseTextureEditTool::Render(IToolsContextRenderAPI* RenderAPI)
{
	if (RenderAPI) {
		CameraState = RenderAPI->GetCameraState();
		LastViewInfo.Initialize(RenderAPI);
	}
}


void UCTRuntimeBaseTextureEditTool::PushFullImageUpdate()
{
	if (!IsActivePaintTextureValid()) return;
	FTextureResource* CheckResource = ActivePaintTexture->GetResource();
	if (!CheckResource) return;

	bActivePaintBufferDirty = true;
	bAnyEditsMade = true;

	UTexture2D* LambdaTexture = ActivePaintTexture;
	int LambdaWidth = PaintTextureWidth, LambdaHeight = PaintTextureHeight;
	const FColor* LambdaBuffer = TextureColorBuffer4b.GetData();

	ENQUEUE_RENDER_COMMAND(CTPaintFullUpdate)(
		[LambdaTexture, LambdaWidth, LambdaHeight, LambdaBuffer](FRHICommandListImmediate& RHICmdList)
	{
		FTexture2DResource* Resource = (FTexture2DResource*)LambdaTexture->GetResource();
		FUpdateTextureRegion2D UpdateRegion(0, 0, 0, 0, LambdaWidth, LambdaHeight);
		RHIUpdateTexture2D(
			Resource->GetTexture2DRHI(),
			0,
			UpdateRegion,
			LambdaWidth * 4,
			(const uint8*)LambdaBuffer);
	});
}


void UCTRuntimeBaseTextureEditTool::PushRegionImageUpdate(int PixelX, int PixelY, int Width, int Height)
{
	if (!IsActivePaintTextureValid()) return;
	FTextureResource* CheckResource = ActivePaintTexture->GetResource();
	if (!CheckResource) return;

	bActivePaintBufferDirty = true;
	bAnyEditsMade = true;

	UTexture2D* LambdaTexture = ActivePaintTexture;
	int LambdaWidth = PaintTextureWidth;
	const FColor* LambdaBuffer = TextureColorBuffer4b.GetData();

	ENQUEUE_RENDER_COMMAND(CTPaintRegionUpdate)(
		[LambdaTexture, LambdaWidth, PixelX, PixelY, Width, Height, LambdaBuffer](FRHICommandListImmediate& RHICmdList)
	{
		FTexture2DResource* Resource = (FTexture2DResource*)LambdaTexture->GetResource();
		// SrcX/SrcY are ignored by some RHIs (D3D12), so step the buffer pointer to the
		// region origin and pass the row stride as "pitch" instead.
		const uint8* TmpBuffer = (const uint8*)&LambdaBuffer[PixelY * LambdaWidth + PixelX];
		FUpdateTextureRegion2D UpdateRegion;
		UpdateRegion.DestX = PixelX;
		UpdateRegion.DestY = PixelY;
		UpdateRegion.SrcX = 0;
		UpdateRegion.SrcY = 0;
		UpdateRegion.Width = Width;
		UpdateRegion.Height = Height;
		RHIUpdateTexture2D(
			Resource->GetTexture2DRHI(),
			0,
			UpdateRegion,
			LambdaWidth * 4 * sizeof(uint8),
			TmpBuffer);
	});
}


void UCTRuntimeBaseTextureEditTool::SetNearestFilteringOverride(bool bEnable)
{
	bNearestFilterOverride = bEnable;
	if (!ActivePaintTexture)
		return;
	TextureFilter Desired = bEnable ? TF_Nearest : TF_Default;
	if (ActivePaintTexture->Filter == Desired)
		return;

	// Sync the latest CPU-mirror pixels into Mip0 bulk data before UpdateResource(),
	// so the recreated FTexture2DResource starts with the user's current paint state
	// rather than the initial fill color.
	{
		FTexture2DMipMap& Mip = ActivePaintTexture->GetPlatformData()->Mips[0];
		const int64 NumPixels = (int64)PaintTextureWidth * (int64)PaintTextureHeight;
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, TextureColorBuffer4b.GetData(), NumPixels * sizeof(FColor));
		Mip.BulkData.Unlock();
	}

	ActivePaintTexture->Filter = Desired;
	ActivePaintTexture->UpdateResource();

	// UpdateResource recreates the FTexture2DResource (and its SamplerStateRHI). Re-bind
	// the texture parameter so the MID picks up the new resource on the render thread
	// instead of caching the stale one.
	if (ActivePaintMaterial) {
		ActivePaintMaterial->SetTextureParameterValue(SourceTextureParamName, ActivePaintTexture);
	}
}


bool UCTRuntimeBaseTextureEditTool::CanCurrentlyNestedCancel()
{
	// Only intercept the cancel when there's work to lose. With no edits, returning false lets the
	// framework cancel the tool immediately (no confirmation prompt).
	return HasActiveTextureEdits();
}

bool UCTRuntimeBaseTextureEditTool::ExecuteNestedCancelCommand()
{
	// A confirmation dialog is already up — consume this cancel without stacking a second one.
	if (bCancelConfirmActive)
		return true;

	UCotangentAppSubsystem* App = UCotangentAppSubsystem::Get();
	if (App == nullptr)
		return false;  // can't prompt; let the framework complete the cancel normally

	bCancelConfirmActive = true;
	TWeakObjectPtr<UCTRuntimeBaseTextureEditTool> WeakThis(this);
	const bool bShown = App->ShowConfirmationDialog(
		LOCTEXT("CancelConfirmTitle", "Discard Edits?").ToString(),
		LOCTEXT("CancelConfirmMessage", "You have unsaved texture edits. Cancelling this tool will discard them. Are you sure?").ToString(),
		LOCTEXT("CancelConfirmDiscard", "Discard Edits").ToString(),
		LOCTEXT("CancelConfirmKeep", "Keep Editing").ToString(),
		[WeakThis](bool bConfirmed)
		{
			UCTRuntimeBaseTextureEditTool* Tool = WeakThis.Get();
			if (Tool == nullptr)
				return;
			Tool->bCancelConfirmActive = false;
			if (bConfirmed && Tool->GetToolManager() != nullptr)
			{
				// Drive the actual cancel now that the user confirmed. PostActiveToolShutdownRequest
				// routes through the framework's normal deactivate path (Shutdown(Cancel)).
				Tool->GetToolManager()->PostActiveToolShutdownRequest(Tool, EToolShutdownType::Cancel);
			}
		});

	if (!bShown)
	{
		// Couldn't show the dialog (already one up, somehow) — fall back to a normal cancel.
		bCancelConfirmActive = false;
		return false;
	}

	// Consume the cancel; the dialog's result callback drives the real shutdown if confirmed.
	return true;
}


FColor UCTRuntimeBaseTextureEditTool::ConvertToFColor(const FLinearColor& LinearColor) const
{
	return LinearColor.ToFColor(bIsSRGB);
}

FLinearColor UCTRuntimeBaseTextureEditTool::ConvertToLinear(const FColor& Color) const
{
	return bIsSRGB ? FLinearColor::FromSRGBColor(Color) : Color.ReinterpretAsLinear();
}


bool UCTRuntimeBaseTextureEditTool::ComputeHitPixel(
	const FRay& WorldRay, const FHitResult& HitResult,
	FVector3d& LocalPoint, FVector3d& LocalNormal,
	int& HitTriangleID,
	FVector2f& HitUVPos, UE::Geometry::FVector2i& HitPixelCoords) const
{
	LocalPoint = FVector3d::Zero();
	LocalNormal = FVector3d::UnitZ();
	HitPixelCoords = FVector2i(-1, -1);
	HitUVPos = FVector2f(-1, -1);
	HitTriangleID = -1;

	bool bOK = false;
	PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh)
	{
		HitTriangleID = HitResult.FaceIndex;
		if (Mesh.IsTriangle(HitTriangleID) == false) return;
		const FDynamicMeshAttributeSet* Attribs = Mesh.Attributes();
		const FDynamicMeshUVOverlay* UVOverlay = Attribs ? Attribs->PrimaryUV() : nullptr;
		if (!UVOverlay || UVOverlay->IsSetTriangle(HitTriangleID) == false) return;

		LocalPoint = TargetTransform.InverseTransformPosition(HitResult.ImpactPoint);
		LocalNormal = Mesh.GetTriNormal(HitTriangleID);

		FTriangle3d Tri;
		Mesh.GetTriVertices(HitTriangleID, Tri.V[0], Tri.V[1], Tri.V[2]);
		FVector3d BaryCoords = Tri.GetBarycentricCoords(LocalPoint);

		FVector2f U, V, W;
		UVOverlay->GetTriElements(HitTriangleID, U, V, W);

		HitUVPos = (float)BaryCoords.X * U + (float)BaryCoords.Y * V + (float)BaryCoords.Z * W;

		HitPixelCoords.X = (int)(HitUVPos.X * (float)PaintTextureWidth);
		HitPixelCoords.Y = (int)(HitUVPos.Y * (float)PaintTextureHeight);
		if (HitPixelCoords.X >= 0 && HitPixelCoords.X < PaintTextureWidth &&
			HitPixelCoords.Y >= 0 && HitPixelCoords.Y < PaintTextureHeight)
			bOK = true;
	});
	return bOK;
}


#undef LOCTEXT_NAMESPACE
