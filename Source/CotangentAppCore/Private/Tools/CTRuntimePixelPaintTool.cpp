#include "Tools/CTRuntimePixelPaintTool.h"
#include "InteractiveToolManager.h"
#include "InputState.h"

#include "PreviewMesh.h"

#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputBehaviors/GSClickOrDragBehavior.h"

#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"
#include "Tools/CTToolUtils.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "TriangleTypes.h"

#include "Materials/MaterialInterface.h"

#include "Math/GSVector2.h"   // GS::WrapToUnitRect
#include "Math/GSVector4.h"
#include "Math/GSIntAxisBox2.h"
#include "Image/GSImage.h"
#include "Image/GSPixelPainting.h"
#include "Utility/GSUETextureUtil.h"   // GS::SampleTextureBufferAtUV


using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTRuntimePixelPaintTool"


namespace local
{
	static const int CTRuntimePixelPaintTool_ShiftModifier = 1;
	static const int CTRuntimePixelPaintTool_CtrlModifier = 2;
}


class FCTPixelPaint_PixelsChange : public FToolCommandChange
{
public:
	struct FPixelChangeInfo
	{
		int LinearPixelIndex;
		FLinearColor InitialColor;
		FLinearColor FinalColor;
	};
	TArray<FPixelChangeInfo> ChangeList;

	virtual void Apply(UObject* Object) override;
	virtual void Revert(UObject* Object) override;
	virtual FString ToString() const override { return TEXT("FCTPixelPaint_PixelsChange"); }
};


UCTRuntimePixelPaintToolBuilder::UCTRuntimePixelPaintToolBuilder()
{
	// TODO: replace with the path to the simple BaseColor-only paint material once authored.

	SourceMaterialPath = FSoftObjectPath(TEXT("/Game/CotanContent/M_PixelPaint_BaseColor.M_PixelPaint_BaseColor"));
	InitialTextureSize = 512;
}

bool UCTRuntimePixelPaintToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return GS::GetSingleTargetMeshSO() != nullptr;
}

UInteractiveTool* UCTRuntimePixelPaintToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTRuntimePixelPaintTool* NewTool = NewObject<UCTRuntimePixelPaintTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->TargetMesh = GS::GetSingleTargetMeshSO();

	// Prefer the target's MaterialSet, when present: each GSMaterial becomes a paintable
	// slot. The active slot drives the live paint MID and seeds the paint texture from its
	// BaseColor image; non-active slots render with their own MIDs. Falls back to the
	// configured SourceMaterialPath/InitialTextureSize when no MaterialSet is present.
	if (NewTool->TargetMesh) {
		if (UGSMaterialSet* MatSet = NewTool->TargetMesh->GetMaterialSet()) {
			NewTool->SourceGSMaterials.Reserve(MatSet->Materials.Num());
			for (UGSMaterial* Mat : MatSet->Materials) {
				NewTool->SourceGSMaterials.Add(Mat);
			}
		}
	}

	UMaterialInterface* SrcMaterial = nullptr;
	if (SourceMaterialPath.IsValid()) {
		SrcMaterial = Cast<UMaterialInterface>(SourceMaterialPath.TryLoad());
	}
	NewTool->SourceMaterial = SrcMaterial;

	NewTool->InitialTextureWidth = InitialTextureSize;
	NewTool->InitialTextureHeight = InitialTextureSize;

	return NewTool;
}


UCTRuntimePixelPaintTool::UCTRuntimePixelPaintTool()
{
	SetToolDisplayName(LOCTEXT("ToolName", "Pixel Paint"));
}


void UCTRuntimePixelPaintTool::Setup()
{
	UCTRuntimeBaseTextureEditTool::Setup();

	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::CTRuntimePixelPaintTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::CTRuntimePixelPaintTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::CTRuntimePixelPaintTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::CTRuntimePixelPaintTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	Settings = NewObject<UCTRuntimePixelPaintToolSettings>(this);
	Settings->RestoreProperties(this);
	AddToolPropertySource(Settings);

	Settings->WatchProperty(Settings->bNearestFilter, [this](bool bEnable) {
		SetNearestFilteringOverride(bEnable);
	});
	SetNearestFilteringOverride(Settings->bNearestFilter);

	if (!PreviewMesh)
		return;
	bool bHaveUVLayer = true;
	PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		const FDynamicMeshUVOverlay* UVOverlay = (Mesh.HasAttributes()) ? Mesh.Attributes()->PrimaryUV() : nullptr;
		if (UVOverlay == nullptr || UVOverlay->ElementCount() == 0)
			bHaveUVLayer = false;
	});
	if (!bHaveUVLayer) {
		GetToolManager()->DisplayMessage(
			LOCTEXT("MissingUVs", "Mesh has no UVs, so it is not paintable. Generate UVs for it first."),
			EToolMessageLevel::UserWarning);
	}
}


void UCTRuntimePixelPaintTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
		TEXT("ToggleNearest"),
		LOCTEXT("ToggleNearest", "Toggle Nearest Filtering"),
		LOCTEXT("ToggleNearest_Tooltip", "Toggle the active filtering mode between Nearest and texture default"),
		EModifierKey::None, EKeys::N,
		[this]() {
			Settings->bNearestFilter = !Settings->bNearestFilter;
			SetNearestFilteringOverride(Settings->bNearestFilter);
			NotifyOfPropertyChangeByTool(Settings);
		});

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 200,
		TEXT("PickColor"),
		LOCTEXT("PickColor", "Pick Paint Color"),
		LOCTEXT("PickColor_Tooltip", "Sample the color under the cursor as the Paint color"),
		EModifierKey::Shift, EKeys::G,
		[this]() { PickColorAtCursor(false); });

	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 201,
		TEXT("PickErase"),
		LOCTEXT("PickErase", "Pick Erase Color"),
		LOCTEXT("PickErase_Tooltip", "Sample the color under the cursor as the Erase color"),
		EModifierKey::Shift | EModifierKey::Control, EKeys::G,
		[this]() { PickColorAtCursor(true); });
}


void UCTRuntimePixelPaintTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::CTRuntimePixelPaintTool_ShiftModifier) {
		bShiftToggle = bIsOn;
	} else if (ModifierID == local::CTRuntimePixelPaintTool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}


void UCTRuntimePixelPaintTool::PickColorAtCursor(bool bSecondary)
{
	if (!IsActivePaintTextureValid() || TextureColorBuffer4b.Num() == 0)
		return;
	if (LastHitUVPos.X < 0 || LastHitUVPos.Y < 0)
		return;

	FColor PickedColor = FColor::White;
	const bool bNearest = (ActivePaintTexture && ActivePaintTexture->Filter == TF_Nearest);
	if (GS::SampleTextureBufferAtUV(TextureColorBuffer4b.GetData(), PaintTextureWidth, PaintTextureHeight,
			(FVector2d)LastHitUVPos, PickedColor, bNearest))
	{
		FLinearColor Linear = ConvertToLinear(PickedColor);
		SetActiveColor(Linear, bSecondary, /*bDisableChangeNotification=*/false);
	}
}


void UCTRuntimePixelPaintTool::SetActiveColor(FLinearColor NewColor, bool bSetSecondary, bool bDisableChangeNotification)
{
	if (bSetSecondary)
		Settings->EraseColor = NewColor;
	else
		Settings->PaintColor = NewColor;

	Settings->Palette.AddNewPaletteColor(NewColor);

	if (bDisableChangeNotification)
		Settings->SilentUpdateWatched();
	NotifyOfPropertyChangeByTool(Settings);
}


void UCTRuntimePixelPaintTool::OnActiveTargetTextureInitialized()
{
	ImageBuffer = MakeShared<GS::Image4f>();
	ImageBuffer->InitializeFuncLinear(PaintTextureWidth, PaintTextureHeight, GS::EGSPixelFormat::RGBA32F, [this](int64 LinearPixelIndex) {
		FColor SRGBColor = TextureColorBuffer4b[LinearPixelIndex];
		return (Vector4f)ConvertToLinear(SRGBColor);
	});
}


void UCTRuntimePixelPaintTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings) {
		Settings->SaveProperties(this);
	}

	bInStroke = false;
	PendingPixelStamps.Reset();
	if (ActiveStrokeInfo) {
		ActiveStrokeInfo->EndStroke();
		ActiveStrokeInfo.Reset();
	}
	ImageBuffer.Reset();

	// Base Shutdown() handles the accept-time write-back: on a non-cancel shutdown it commits
	// TextureColorBuffer4b into the active GSMaterial's BaseColor and emits the durable undo record.
	UCTRuntimeBaseTextureEditTool::Shutdown(ShutdownType);
}


void UCTRuntimePixelPaintTool::OnTick(float DeltaTime)
{
	if (bInStroke) {
		AddStampFromWorldRay(LastWorldRay);
	}
	ApplyPendingStamps();
}


FInputRayHit UCTRuntimePixelPaintTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	if (!IsActivePaintTextureValid() || !PreviewMesh)
		return FInputRayHit();
	FHitResult OutHit;
	if (PreviewMesh->FindRayIntersection(PressPos.WorldRay, OutHit))
		return FInputRayHit(OutHit.Distance);
	return FInputRayHit();
}

void UCTRuntimePixelPaintTool::OnClickPress(const FInputDeviceRay& PressPos)
{
	if (!IsActivePaintTextureValid() || !ImageBuffer)
		return;

	ActiveStrokeInfo = MakeShared<GS::PixelPaintStroke>();
	const FIndex4i ChannelFlags = Settings->ChannelFilter.AsFlags();
	ActiveStrokeInfo->ChannelFilter = Vector4f((float)ChannelFlags.A, (float)ChannelFlags.B, (float)ChannelFlags.C, (float)ChannelFlags.D);
	ActiveStrokeInfo->BeginStroke();

	bInStroke = true;
	LastWorldRay = PressPos.WorldRay;
}

void UCTRuntimePixelPaintTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
	LastWorldRay = DragPos.WorldRay;
}

void UCTRuntimePixelPaintTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
	if (!bInStroke)
		return;
	bInStroke = false;
	ApplyPendingStamps();

	if (ActiveStrokeInfo)
	{
		// Emit a single undo record for the whole stroke. Initial = pre-stroke pixel color,
		// Final = current image-buffer pixel color (post-stroke).
		TUniquePtr<FCTPixelPaint_PixelsChange> NewChange = MakeUnique<FCTPixelPaint_PixelsChange>();
		NewChange->ChangeList.SetNum((int)ActiveStrokeInfo->GetNumModifiedPixels());
		int Index = 0;
		ActiveStrokeInfo->EnumerateModifiedPixels([&](const PixelPaintStroke::ModifiedPixel& PixelInfo) {
			NewChange->ChangeList[Index].LinearPixelIndex = PixelInfo.PixelIndex;
			NewChange->ChangeList[Index].InitialColor = (FLinearColor)PixelInfo.OriginalColor;
			NewChange->ChangeList[Index].FinalColor = (FLinearColor)ImageBuffer->GetPixel(PixelInfo.PixelIndex);
			Index++;
		});
		GetToolManager()->EmitObjectChange(this, MoveTemp(NewChange), LOCTEXT("PaintStroke", "Pixel Stroke"));

		ActiveStrokeInfo->EndStroke();
		ActiveStrokeInfo.Reset();
	}
}

void UCTRuntimePixelPaintTool::OnTerminateDragSequence()
{
	if (bInStroke)
		CancelActiveStroke();
}


void UCTRuntimePixelPaintTool::CancelActiveStroke()
{
	PendingPixelStamps.Reset();

	// Revert pixels touched by the in-progress stroke back to their pre-stroke values.
	// Used when the stroke is aborted (terminate-drag, or undo arriving mid-stroke).
	if (ActiveStrokeInfo && ImageBuffer) {
		ActiveStrokeInfo->EnumerateModifiedPixels([&](const PixelPaintStroke::ModifiedPixel& PixelInfo) {
			ImageBuffer->SetPixel(PixelInfo.PixelIndex, PixelInfo.OriginalColor);
			TextureColorBuffer4b[PixelInfo.PixelIndex] = ConvertToFColor((FLinearColor)PixelInfo.OriginalColor);
		});
		ActiveStrokeInfo->EndStroke();
		ActiveStrokeInfo.Reset();
	}
	PushFullImageUpdate();

	bInStroke = false;
}


void UCTRuntimePixelPaintTool::UndoRedoPixelsChange(const FCTPixelPaint_PixelsChange& Change, bool bUndo)
{
	if (bInStroke)
		CancelActiveStroke();
	if (!ImageBuffer)
		return;

	const int N = Change.ChangeList.Num();
	for (int k = 0; k < N; ++k)
	{
		const FCTPixelPaint_PixelsChange::FPixelChangeInfo& V = Change.ChangeList[k];
		FLinearColor NewColor = bUndo ? V.InitialColor : V.FinalColor;
		ImageBuffer->SetPixel(V.LinearPixelIndex, (Vector4f)NewColor);
		TextureColorBuffer4b[V.LinearPixelIndex] = ConvertToFColor(NewColor);
	}

	PushFullImageUpdate();
}


void FCTPixelPaint_PixelsChange::Apply(UObject* Object)
{
	if (UCTRuntimePixelPaintTool* Tool = Cast<UCTRuntimePixelPaintTool>(Object))
		Tool->UndoRedoPixelsChange(*this, false);
}
void FCTPixelPaint_PixelsChange::Revert(UObject* Object)
{
	if (UCTRuntimePixelPaintTool* Tool = Cast<UCTRuntimePixelPaintTool>(Object))
		Tool->UndoRedoPixelsChange(*this, true);
}


FInputRayHit UCTRuntimePixelPaintTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	if (!PreviewMesh)
		return FInputRayHit();
	FHitResult OutHit;
	if (PreviewMesh->FindRayIntersection(PressPos.WorldRay, OutHit))
		return FInputRayHit(OutHit.Distance, OutHit.Normal);
	return FInputRayHit();
}

void UCTRuntimePixelPaintTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
	OnUpdateHover(DevicePos);
}

bool UCTRuntimePixelPaintTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	if (!PreviewMesh)
		return true;

	FHitResult OutHit;
	if (PreviewMesh->FindRayIntersection(DevicePos.WorldRay, OutHit))
	{
		FVector3d LocalPoint, LocalNormal;
		ComputeHitPixel(DevicePos.WorldRay, OutHit, LocalPoint, LocalNormal,
			LastHitTriangleID, LastHitUVPos, LastHitPixel);
	}
	return true;
}

void UCTRuntimePixelPaintTool::OnEndHover()
{
	LastHitUVPos = FVector2f(-1, -1);
	LastHitPixel = FVector2i(-1, -1);
	LastHitTriangleID = -1;
}


void UCTRuntimePixelPaintTool::AddStampFromWorldRay(const FRay& WorldRay)
{
	if (!PreviewMesh)
		return;

	FHitResult OutHit;
	if (!PreviewMesh->FindRayIntersection(WorldRay, OutHit))
		return;

	// Inline (wrap-aware) version of ComputeHitPixel: compute UV from barycentrics,
	// wrap into [0,1) so painting on tiled UVs is supported, then convert to pixel coords.
	int HitPixelX = -1, HitPixelY = -1;
	PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh)
	{
		if (!Mesh.IsTriangle(OutHit.FaceIndex))
			return;
		const FDynamicMeshAttributeSet* Attribs = Mesh.Attributes();
		const FDynamicMeshUVOverlay* UVOverlay = Attribs ? Attribs->PrimaryUV() : nullptr;
		if (!UVOverlay || !UVOverlay->IsSetTriangle(OutHit.FaceIndex))
			return;

		FVector3d LocalPoint = TargetTransform.InverseTransformPosition(OutHit.ImpactPoint);

		FTriangle3d Tri;
		Mesh.GetTriVertices(OutHit.FaceIndex, Tri.V[0], Tri.V[1], Tri.V[2]);
		FVector3d BaryCoords = Tri.GetBarycentricCoords(LocalPoint);

		FVector2f U, V, W;
		UVOverlay->GetTriElements(OutHit.FaceIndex, U, V, W);

		FVector2f UVPos = (float)BaryCoords.X * U + (float)BaryCoords.Y * V + (float)BaryCoords.Z * W;
		UVPos = GS::WrapToUnitRect((Vector2f)UVPos);

		HitPixelX = (int)(UVPos.X * (float)PaintTextureWidth);
		HitPixelY = (int)(UVPos.Y * (float)PaintTextureHeight);
	});

	if (HitPixelX < 0 || HitPixelY < 0 ||
		HitPixelX >= PaintTextureWidth || HitPixelY >= PaintTextureHeight)
		return;

	PendingPixelStamps.Add(FPendingStamp{ FVector2i(HitPixelX, HitPixelY) });
}


void UCTRuntimePixelPaintTool::ApplyPendingStamps()
{
	if (PendingPixelStamps.Num() == 0) return;
	if (!ActiveStrokeInfo || !ImageBuffer) {
		PendingPixelStamps.Reset();
		return;
	}

	// Holding Shift or Ctrl during a stroke paints with the secondary (erase) color.
	const FLinearColor PaintColor = (bShiftToggle || bCtrlToggle) ? Settings->EraseColor : Settings->PaintColor;
	const float StrokeAlpha = Settings->Alpha;
	const float StampPower = 1.0f;

	AxisBox2i AccumPixelRect = AxisBox2i::Empty();
	bool bImageModified = false;
	for (const FPendingStamp& Stamp : PendingPixelStamps)
	{
		ActiveStrokeInfo->AppendStrokeStamp(Stamp.Pixel, StampPower, (Vector4f)PaintColor, StrokeAlpha, *ImageBuffer,
			[&](const Vector2i& PixelPos, const Vector4f& NewLinearColor)
		{
			FColor NewFColor = ConvertToFColor((FLinearColor)NewLinearColor);
			int ImageIndex = PixelPos.Y * PaintTextureWidth + PixelPos.X;
			if (TextureColorBuffer4b[ImageIndex] != NewFColor) {
				TextureColorBuffer4b[ImageIndex] = NewFColor;
				bImageModified = true;
			}
			AccumPixelRect.Contain(PixelPos);
		});
	}
	PendingPixelStamps.Reset();
	if (!bImageModified)
		return;

	PushRegionImageUpdate(AccumPixelRect.Min.X, AccumPixelRect.Min.Y,
		(int)AccumPixelRect.CountX(), (int)AccumPixelRect.CountY());
}


#undef LOCTEXT_NAMESPACE
