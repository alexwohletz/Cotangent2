#include "Tools/CTMeshLabelTool.h"
#include "InteractiveToolManager.h"
#include "ToolDataVisualizer.h"
#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "GSToolsSystem.h"
#include "Tools/GSToolUtils.h"
#include "Tools/CTToolUtils.h"
#include "PreviewMesh.h"
#include "Mechanics/RightClickDragClutchMechanic.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"

#include "Parameterization/MeshLocalParam.h"
#include "DynamicSubmesh3.h"
#include "DynamicMeshEditor.h"
#include "Parameterization/DynamicMeshUVEditor.h"
#include "DynamicMesh/MeshNormals.h"
#include "DynamicMesh/MeshTransforms.h"
#include "Operations/MeshPlaneCut.h"
#include "Arrangement2d.h"
#include "DynamicMesh/Operations/MergeCoincidentMeshEdges.h"
#include "Operations/OffsetMeshRegion.h"
#include "Selections/MeshConnectedComponents.h"

#include "BaseBehaviors/MouseHoverBehavior.h"
#include "InputBehaviors/GSClickOrDragBehavior.h"

#include "Text3DComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ConversionUtils/SceneComponentToDynamicMesh.h"
#include "Engine/Font.h"

using namespace UE::Geometry;
using namespace UE::Conversion;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTMeshLabelTool"

bool UCTMeshLabelToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return (GS::GetSingleTargetMeshSO() != nullptr);
}

UInteractiveTool* UCTMeshLabelToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTMeshLabelTool* NewTool = NewObject<UCTMeshLabelTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->TargetMeshSO = GS::GetSingleTargetMeshSO();
	return NewTool;
}


namespace local
{
	static const int UCTMeshLabelTool_ShiftModifier = 1;
	static const int UCTMeshLabelTool_CtrlModifier = 2;
}



void UCTMeshLabelTool::Setup()
{
	UGSClickOrDragInputBehavior* DragBehavior = NewObject<UGSClickOrDragInputBehavior>();
	DragBehavior->Modifiers.RegisterModifier(local::UCTMeshLabelTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	DragBehavior->Modifiers.RegisterModifier(local::UCTMeshLabelTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	//DragBehavior->SetDragWheelBehavior();
	DragBehavior->Initialize(this, this);
	AddInputBehavior(DragBehavior);

	UMouseHoverBehavior* HoverBehavior = NewObject<UMouseHoverBehavior>();
	HoverBehavior->Modifiers.RegisterModifier(local::UCTMeshLabelTool_ShiftModifier, FInputDeviceState::IsShiftKeyDown);
	HoverBehavior->Modifiers.RegisterModifier(local::UCTMeshLabelTool_CtrlModifier, FInputDeviceState::IsCtrlKeyDown);
	HoverBehavior->Initialize(this);
	AddInputBehavior(HoverBehavior);

	// brush-size clutch mechanic
	ResizeClutchMechanic = NewObject<URightClickDragClutchMechanic>(this);
	ResizeClutchMechanic->Setup(this, [this](const FInputDeviceState& state) { return bShiftToggle || bCtrlToggle; });
	ResizeClutchMechanic->OnClutchDelta2D = [this](float deltax, float deltay) {
		float delta = deltax + -deltay;
		float invdelta = deltax + deltay;
		if (bShiftToggle && bCtrlToggle) 
			Settings->CharHeight = FMath::Clamp(Settings->CharHeight + delta * 0.01f, 0.1f, 50.0f);
		else if (bShiftToggle)
			Settings->Rotation += invdelta * 0.1f;
		else if ( bCtrlToggle)
			Settings->Height = FMath::Clamp(Settings->Height + delta * 0.01f, -10, 10);
	};


	Settings = NewObject<UCTMeshLabelToolSettings>(this);
	AddToolPropertySource(Settings);
	Settings->WatchProperty(Settings->Height, [this](float) { bFinalResultPending = true; });
	Settings->WatchProperty(Settings->Rotation, [this](float) { bROIUpdatePending = true; });
	Settings->WatchProperty(Settings->OffsetMode, [this](ECTMeshLabelOffsetMode) { bROIUpdatePending = true; });

	Settings->WatchProperty(Settings->CharHeight, [this](float) { UpdateTextComponentSetting(); });
	Settings->WatchProperty(Settings->Text, [this](FString) { OnTextRebuildRequired(); });
	Settings->RestoreProperties(this);


	TargetPreviewMesh = NewObject<UPreviewMesh>(this);
	TargetPreviewMesh->CreateInWorld(this->TargetWorld, TargetMeshSO->GetTransform());
	GS::ConfigurePreviewMeshForToolSystem(TargetPreviewMesh, true, true);
	TargetMeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		TargetPreviewMesh->UpdatePreview(&Mesh);
	});
	TargetPreviewMesh->EnableSecondaryTriangleBuffers( [this](const FDynamicMesh3*, int tid) { 
		return this->IsTriInTextROI(tid); 
	});
	TargetPreviewMesh->SetSecondaryBuffersVisibility(false);

	TextPreviewMesh = NewObject<UPreviewMesh>(this);
	TextPreviewMesh->CreateInWorld(this->TargetWorld, TargetMeshSO->GetTransform());
	GS::ConfigurePreviewMeshForToolSystem(TextPreviewMesh, true, true);
	TextPreviewMesh->EnableSecondaryTriangleBuffers( [this](const FDynamicMesh3*, int tid) {
		return this->IsTriInLetter(tid);
	});
	TextPreviewMesh->SetSecondaryRenderMaterial(UGSSceneSubsystem::Get()->MeshSelectionMaterial);


	TextComponentActor = TargetWorld->SpawnActor<AActor>();
	this->TextComponent = NewObject<UText3DComponent>(TextComponentActor);
	TextComponentActor->SetRootComponent(TextComponent);
	TextComponent->RegisterComponent();
	TextComponent->SetText( FText::FromString("MyLabel") );
	//TextComponent->SetWorldTransform((FTransform)UE::ToolTarget::GetLocalToWorldTransform(Target));
	TextComponent->SetHasMaxHeight(true);
	TextComponent->SetMaxHeight(Settings->CharHeight);
	TextComponent->SetHorizontalAlignment(EText3DHorizontalTextAlignment::Center);
	TextComponentActor->SetActorHiddenInGame(true);

	TextComponent->OnTextGenerated().AddUObject(this, &UCTMeshLabelTool::OnTextUpdateComplete);

	bTextComponentUpdatePending = true;

	TargetMeshSO->SetVisible(false);
}

bool UCTMeshLabelTool::IsTriInTextROI(int TriangleID) const
{
	return TextROI.Contains(TriangleID);
}
bool UCTMeshLabelTool::IsTriInLetter(int TriangleID) const
{
	return TextTris.Contains(TriangleID);
}

void UCTMeshLabelTool::OnTextRebuildRequired()
{
	bTextComponentUpdatePending = true;
}

void UCTMeshLabelTool::UpdateTextComponent()
{
	if (!bTextComponentUpdatePending)
		return;

	TArray<FString> tmp;
	Settings->Text.ParseIntoArrayLines(tmp, true);
	CurrentNumLines = tmp.Num();

	TextComponent->SetText(FText::FromString(Settings->Text));
	TextComponent->SetMaxHeight(Settings->CharHeight * CurrentNumLines);
	TextComponent->Rebuild();
	bTextComponentUpdatePending = false;

	bWaitingForTextComponentUpdate = true;
}

void UCTMeshLabelTool::OnTextUpdateComplete()
{
	bWaitingForTextComponentUpdate = false;
	UpdateLettersInfo();
	bROIUpdatePending = true;
}

void UCTMeshLabelTool::UpdateTextComponentSetting()
{
	TextComponent->SetMaxHeight(Settings->CharHeight * CurrentNumLines);
	UpdateLettersInfo();
	bROIUpdatePending = true;
}

void UCTMeshLabelTool::UpdateLettersInfo()
{
	FDynamicMesh3 AccumMesh;
	AccumMesh.EnableTriangleGroups();
	AccumMesh.EnableAttributes();
	AccumMesh.Attributes()->EnableMaterialID();
	FDynamicMeshEditor Editor(&AccumMesh);

	FTransform ObjTransform = TextPreviewMesh->GetTransform();

	TArray<USceneComponent*> Children;
	TextComponentActor->GetComponents(Children, true);
	for (USceneComponent* Component : Children)
	{
		if (UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(Component))
		{
			FTransform LetterTransform = SMC->GetComponentTransform();

			UStaticMesh* StaticMesh = SMC->GetStaticMesh();
			FDynamicMesh3 LetterMesh;
			FText ErrMessage;
			FStaticMeshConversionOptions Options;
			if (UE::Conversion::StaticMeshToDynamicMesh(StaticMesh, LetterMesh, ErrMessage, Options, EMeshLODType::RenderData))
			{
				FMeshIndexMappings tmp;
				Editor.AppendMesh(&LetterMesh, tmp, [&](int, const FVector3d& v) { return LetterTransform.TransformPosition(v); });
			}
		}
	}

	// text mesh is unwelded
	AccumMesh.DiscardAttributes();
	FMergeCoincidentMeshEdges Merge(&AccumMesh);
	Merge.Apply();

	// orient text mesh so it is centered at origin, Z-up, and aligned w/ X axis
	FAxisAlignedBox3d TextBounds = AccumMesh.GetBounds();
	MeshTransforms::Translate(AccumMesh, -TextBounds.Center());
	MeshTransforms::Rotate(AccumMesh, FRotator(-90, 0, 0), FVector3d::Zero());	// rotate to point along +Z. Note this is a rotation around Y, as text is aligned w/ Y
	MeshTransforms::Rotate(AccumMesh, FRotator(0, 90, 0), FVector3d::Zero());	// rotate around z to align text w/ positive X axis
	TextBounds = AccumMesh.GetBounds();

	// plane-cut through the origin to get text curves
	FFrame3d CutPlane(FVector3d::Zero(), FVector3d::UnitZ());
	FMeshPlaneCut Cut(&AccumMesh, CutPlane.Origin, CutPlane.Z());
	Cut.Cut();

	LettersBounds2D = FAxisAlignedBox2d::Empty();
	LettersPolygons.Reset();
	for (const auto& Boundary : Cut.OpenBoundaries)
	{
		for (const FEdgeLoop& Loop : Boundary.CutLoops)
		{
			FPolygon2d PlanarPolygon;
			int NumLoopV = Loop.Vertices.Num();
			for (int i = 0; i < NumLoopV; ++i) {
				FVector3d A = AccumMesh.GetVertex(Loop.Vertices[i]);
				PlanarPolygon.AppendVertex(CutPlane.ToPlaneUV(A));
			}
			PlanarPolygon.Simplify();		// default simplify...
			LettersBounds2D.Contain(PlanarPolygon.GetVertices());
			LettersPolygons.Add(MoveTemp(PlanarPolygon));
		}
	}
}

void UCTMeshLabelTool::UpdateFinalResult()
{
	if (LastTextROIMesh.TriangleCount() == 0)
		return;

	FVector3d LocalFrameZ = TargetMeshSO->GetTransform().InverseTransformVectorNoScale(WorldFrame.Z());

	// make UV-space version of ROI mesh, and build a BVH for it
	FDynamicMeshUVOverlay* TextROIUV = LastTextROIMesh.Attributes()->PrimaryUV();
	FDynamicMesh3 UVMesh;
	FAxisAlignedBox2d UVBounds = FAxisAlignedBox2d::Empty();
	for (int tid : LastTextROIMesh.TriangleIndicesItr()) {
		FVector2f TriUV[3];
		TextROIUV->GetTriElements(tid, TriUV[0], TriUV[1], TriUV[2]);
		UVBounds.Contain((FVector2d)TriUV[0]); UVBounds.Contain((FVector2d)TriUV[1]); UVBounds.Contain((FVector2d)TriUV[2]);
		int a = UVMesh.AppendVertex(FVector3d(TriUV[0].X, TriUV[0].Y, 0));
		int b = UVMesh.AppendVertex(FVector3d(TriUV[1].X, TriUV[1].Y, 0));
		int c = UVMesh.AppendVertex(FVector3d(TriUV[2].X, TriUV[2].Y, 0));
		int new_tid = UVMesh.AppendTriangle(a, b, c);
		ensure(new_tid == tid);
	}
	FDynamicMeshAABBTree3 Spatial2D(&UVMesh, true);

	// need 2D BVH...

	FArrangement2d Arrangement(UVBounds);

	int BoundaryID = 1;

	for (int tid : LastTextROIMesh.TriangleIndicesItr()) {
		FVector2f TriV[3];
		TextROIUV->GetTriElements(tid, TriV[0], TriV[1], TriV[2]);
		FIndex3i TriE = LastTextROIMesh.GetTriEdges(tid);
		for (int j = 0; j < 3; ++j) {
			int use_gid = LastTextROIMesh.IsBoundaryEdge(TriE[j]) ? BoundaryID : -1;
			Arrangement.Insert(FSegment2d((FVector2d)TriV[j], (FVector2d)TriV[(j + 1) % 3]), use_gid);
		}
	}

	int HoleBoundaryID = 999999;
	for (const FPolygon2d& Polygon : LettersPolygons)
	{
		Arrangement.Insert(Polygon, HoleBoundaryID);
	}

	TArray<FIndex3i> NewTriangles;
	//bool bOK = Arrangement.TriangulateWithBoundaryAndHoles(NewTriangles, BoundaryID, HoleBoundaryID);
	bool bOK = Arrangement.TriangulateWithBoundary(NewTriangles, BoundaryID);
	ensure(bOK);

	// want to be able to look up EdgeIDs later
	TMap<FIndex2i, int> EdgeIDs;
	for (int eid : Arrangement.Graph.EdgeIndices())	{
		auto Edge = Arrangement.Graph.GetEdge(eid);
		FIndex2i e(FMath::Min(Edge.A, Edge.B), FMath::Max(Edge.A, Edge.B));
		EdgeIDs.Add(e, Edge.Group);
	}

	// construct new UV mesh
	FDynamicMesh3 NewUVMesh;
	NewUVMesh.EnableTriangleGroups();
	NewUVMesh.EnableAttributes();

	TMap<int, int> GraphVIDtoMeshVID;
	//TArray<FIndex3i> TriEdgeGIDs;
	for (FIndex3i Tri : NewTriangles)
	{
		FIndex3i TriV;
		for (int j = 0; j < 3; ++j) {
			const int* found_vid = GraphVIDtoMeshVID.Find(Tri[j]);
			if (found_vid == nullptr) {
				FVector2d V = Arrangement.Graph.GetVertex(Tri[j]);
				int new_vid = NewUVMesh.AppendVertex(FVector3d(V.X, V.Y, 0));
				GraphVIDtoMeshVID.Add(Tri[j], new_vid);
				TriV[j] = new_vid;
			}
			else
				TriV[j] = *found_vid;
		}
		NewUVMesh.AppendTriangle(TriV);
	}

	TArray<int> LetterTris;
	for (int tid : NewUVMesh.TriangleIndicesItr())
	{
		FVector3d Centroid = NewUVMesh.GetTriCentroid(tid);
		FVector2d Centroid2D(Centroid.X, Centroid.Y);

		double WindingSum = 0;
		for (const FPolygon2d& Poly : LettersPolygons)
			WindingSum += Poly.WindingIntegral(Centroid2D);

		if (FMathd::Abs(WindingSum) > 0.1)
			LetterTris.Add(tid);
	}

	// set new group ID on each connected component of letter tris
	FMeshConnectedComponents Components(&NewUVMesh);
	Components.FindConnectedTriangles(LetterTris);
	for (const FMeshConnectedComponents::FComponent& Comp : Components) {
		int new_gid = NewUVMesh.AllocateTriangleGroup();
		for (int tid : Comp.Indices)
			NewUVMesh.SetTriangleGroup(tid, new_gid);
	}

	// map back to 3D
	for (int vid : NewUVMesh.VertexIndicesItr()) {
		FVector3d UVPos3 = NewUVMesh.GetVertex(vid);
		FRay3d TestRay(UVPos3 + FVector3d::UnitX(), -FVector3d::UnitX());
		int hit_tid = Spatial2D.FindNearestHitTriangle(TestRay);
		double temp_dist_sqr;
		if (hit_tid == -1)
			hit_tid = Spatial2D.FindNearestTriangle(UVPos3, temp_dist_sqr);

		FVector3d BaseTriPos[3];
		LastTextROIMesh.GetTriVertices(hit_tid, BaseTriPos[0], BaseTriPos[1], BaseTriPos[2]);
		FVector3d BaseTriUVPos[3];
		UVMesh.GetTriVertices(hit_tid, BaseTriUVPos[0], BaseTriUVPos[1], BaseTriUVPos[2]);

		FVector3d BaryCoords = VectorUtil::BarycentricCoords(UVPos3, BaseTriUVPos[0], BaseTriUVPos[1], BaseTriUVPos[2]);
		FVector3d New3DPos = BaryCoords.X * BaseTriPos[0] + BaryCoords.Y * BaseTriPos[1] + BaryCoords.Z * BaseTriPos[2];
		NewUVMesh.SetVertex(vid, New3DPos);
	}
	NewUVMesh.ReverseOrientation();

	FMeshNormals::InitializeOverlayToPerVertexNormals(NewUVMesh.Attributes()->PrimaryNormals());

	FOffsetMeshRegion Offset(&NewUVMesh);
	Offset.Triangles = LetterTris;
	Offset.DefaultOffsetDistance = Settings->Height;
	if (Settings->OffsetMode == ECTMeshLabelOffsetMode::Wrapped) {
		Offset.ExtrusionVectorType = FOffsetMeshRegion::EVertexExtrusionVectorType::VertexNormal;
	} else {
		Offset.OffsetPositionFunc = [&](const FVector3d& Position, const FVector3d& VertexVector, int Vid) {
			return Position + LocalFrameZ * Offset.DefaultOffsetDistance;
			};
	}
	Offset.Apply();

	NewUVMesh.Attributes()->EnablePrimaryColors();
	

	TextTris.Reset();
	TextTris.Append(LetterTris);
	TextPreviewMesh->UpdatePreview(MoveTemp(NewUVMesh));
}



void UCTMeshLabelTool::OnTick(float DeltaTime)
{
	if (bTextComponentUpdatePending) {
		if (bWaitingForTextComponentUpdate) return;
		UpdateTextComponent();
	}

	if (bROIUpdatePending) {
		UpdateROI();
		bROIUpdatePending = false;
	}

	// todo can split this into embedding polygons and then doing extrude...
	if (bFinalResultPending) {
		UpdateFinalResult();
		bFinalResultPending = false;
	}
}


void UCTMeshLabelTool::Render(IToolsContextRenderAPI* RenderAPI)
{
}

void UCTMeshLabelTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI)
{
}


void UCTMeshLabelTool::RegisterActions(FInteractiveToolActionSet& ActionSet)
{
	ActionSet.RegisterAction(this, (int32)EStandardToolActions::BaseClientDefinedActionID + 100,
		TEXT("SuperQ"), LOCTEXT("SuperQ", "SuperQ"),
		LOCTEXT("SuperQTooltip", "Cycle Extrude Mode"),
		EModifierKey::None, EKeys::Q, [this]() { 
			if ( Settings->OffsetMode == ECTMeshLabelOffsetMode::Fixed)
				Settings->OffsetMode = ECTMeshLabelOffsetMode::Wrapped;
			else
				Settings->OffsetMode = ECTMeshLabelOffsetMode::Fixed;
		});
}

void UCTMeshLabelTool::ResetToDefaults()
{
	static TSet<FString> IgnoreProperties = { TEXT("Text") };

	GS::ResetToDefaults(Settings, &IgnoreProperties);
}


FBox UCTMeshLabelTool::GetWorldSpaceFocusBox()
{
	if (CanAccept())
		return TextPreviewMesh->GetActor()->GetComponentsBoundingBox(true);
	else
		return TargetPreviewMesh->GetActor()->GetComponentsBoundingBox(true);
}


FInputRayHit UCTMeshLabelTool::IsHitByClick(const FInputDeviceRay& ClickPos)
{
	return FInputRayHit();
}
void UCTMeshLabelTool::OnClicked(const FInputDeviceRay& ClickPos)
{
}


FInputRayHit UCTMeshLabelTool::CanBeginClickDragSequence(const FInputDeviceRay& PressPos)
{
	FGSHitResult hitResult;
	if (TargetMeshSO->IntersectRay(PressPos.WorldRay, hitResult)) {
		return FInputRayHit(hitResult.HitDistance);
	}
	return FInputRayHit();
}

void UCTMeshLabelTool::OnClickPress(const FInputDeviceRay& PressPos)
{
	FGSHitResult hitResult;
	if (TargetMeshSO->IntersectRay(PressPos.WorldRay, hitResult)) {
		LastHitResult = hitResult;
		bROIUpdatePending = true;
	}
}

void UCTMeshLabelTool::OnClickDrag(const FInputDeviceRay& DragPos)
{
	FGSHitResult hitResult;
	if (TargetMeshSO->IntersectRay(DragPos.WorldRay, hitResult)) {
		LastHitResult = hitResult;
		bROIUpdatePending = true;
	}
}

void UCTMeshLabelTool::OnClickRelease(const FInputDeviceRay& ReleasePos)
{
}

void UCTMeshLabelTool::OnTerminateDragSequence()
{
}


FInputRayHit UCTMeshLabelTool::BeginHoverSequenceHitTest(const FInputDeviceRay& PressPos)
{
	return FInputRayHit();
}

void UCTMeshLabelTool::OnBeginHover(const FInputDeviceRay& DevicePos)
{
}

bool UCTMeshLabelTool::OnUpdateHover(const FInputDeviceRay& DevicePos)
{
	return false;
}

void UCTMeshLabelTool::OnEndHover()
{
}



void UCTMeshLabelTool::OnUpdateModifierState(int ModifierID, bool bIsOn)
{
	if (ModifierID == local::UCTMeshLabelTool_ShiftModifier) {
		bShiftToggle = bIsOn;
	} else if (ModifierID == local::UCTMeshLabelTool_CtrlModifier) {
		bCtrlToggle = bIsOn;
	}
}

void UCTMeshLabelTool::UpdateROI()
{
	if (LastHitResult.bIsHit == false)
		return;

	// todo frame orientation...
	WorldFrame = FFrame3d(LastHitResult.HitPoint, LastHitResult.HitNormal);

	FTransform MeshTransform = TargetMeshSO->GetTransform();
	FTransform MeshTransformInv = MeshTransform.Inverse();
	FFrame3d LocalFrame = WorldFrame;
	LocalFrame.Transform(MeshTransformInv);
	FFrame3d SeedFrame = LocalFrame;

	// try to keep upright
	//SeedFrame.ConstrainedAlignPerpAxes(1, 0, 2, FVector3d::UnitZ(), FVector3d::UnitX(), 0.95);
	SeedFrame.ConstrainedAlignAxis(1, FVector::UnitZ(), SeedFrame.Z());
	// apply rotation setting
	SeedFrame.Rotate(FQuaterniond(SeedFrame.Z(), Settings->Rotation, true));

	FDynamicMesh3 TextROIMesh;

	TextROI.Reset();
	TargetPreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) 
	{
		// TODO: FDynamicMeshUVEditor below does a lot of the same work, 
		// should write a custom function to combine them...

		TMeshLocalParam<FDynamicMesh3> Param(&Mesh);

		// compute param out to a radius that should be guaranteed to contain the text
		// (this will be quite large for a long string!)
		int SeedTriID = LastHitResult.HitElementID;
		double ParamRadius = LettersBounds2D.DiagonalLength() * 0.75;
		FIndex3i SeedNbrs = Mesh.GetTriangle(SeedTriID);
		Param.ComputeToMaxDistance(SeedFrame, SeedNbrs, ParamRadius);

		// do we need map here?
		TArray<int> ROIVertices; TArray<FVector2d> ROIUVs;
		Param.GetAllComputedUVs(ROIVertices, ROIUVs, ParamRadius);
		TMap<int, FVector2d> ROIMap;
		for (int k = 0; k < ROIVertices.Num(); ++k)
			ROIMap.Add(ROIVertices[k], ROIUVs[k]);

		// clip box for text polys
		FAxisAlignedBox2d UVClipBox = LettersBounds2D;
		UVClipBox.Min -= 0.1 * Settings->CharHeight * FVector2d::One();
		UVClipBox.Max += 0.1 * Settings->CharHeight * FVector2d::One();

		// region-grow out from seed tri, to find UV tris inside clip box
		// while hopefully avoiding any overlaps/etc
		FMeshConnectedComponents::GrowToConnectedTriangles(&Mesh, { SeedTriID }, TextROI, nullptr,
		[&](int TriID, int TriNbrID) {
			FIndex3i Tri = Mesh.GetTriangle(TriNbrID);
			FAxisAlignedBox2d TriUVBox = FAxisAlignedBox2d::Empty();
			for (int j = 0; j < 3; ++j) {
				const FVector2d* FoundP = ROIMap.Find(Tri[j]);
				if (FoundP != nullptr) {
					if (UVClipBox.Contains(*FoundP))
						return true;
					TriUVBox.Contain(*FoundP);
				}
			}
			if ( TriUVBox.Intersects(UVClipBox) )
				return true;	
			return false;
		});
		// maybe should expand to one-rings here, just to be safe?

		// extract tri region as submesh
		TArray<int> SubmeshROI;
		SubmeshROI.Reserve(TextROI.Num());
		for (int tid : TextROI)
			SubmeshROI.Add(tid);
		FDynamicSubmesh3 SubmeshCalc(&Mesh, SubmeshROI);		// faster to ignore some attribs?
		TextROIMesh = MoveTemp(SubmeshCalc.GetSubmesh());

		// recompute expmap UVs on this new submesh
		TArray<int> AllTris;
		for (int tid : TextROIMesh.TriangleIndicesItr())
			AllTris.Add(tid);
		FDynamicMeshUVEditor UVEditor(&TextROIMesh, 0, true);
		UVEditor.SetTriangleUVsFromExpMap(AllTris,
			[](const FVector3d& v) { return v; }, SeedFrame, FVector2d::One(), 5, 0.2, 0.25);
	});

	//FMeshNormals::InitializeOverlayToPerVertexNormals(TextROIMesh.Attributes()->PrimaryNormals());
	LastTextROIMesh = TextROIMesh;

	TargetPreviewMesh->FastNotifySecondaryTrianglesChanged();
	bFinalResultPending = true;
}


bool UCTMeshLabelTool::CanAccept() const
{
	return TextROI.Num() > 0 && TextTris.Num() > 0;
}

void UCTMeshLabelTool::Shutdown(EToolShutdownType ShutdownType)
{
	Settings->SaveProperties(this);
	
	FDynamicMesh3 ResultMesh = MoveTemp(*TargetPreviewMesh->ExtractPreviewMesh());
	FDynamicMesh3 InsertMesh = MoveTemp(*TextPreviewMesh->ExtractPreviewMesh());

	if (TargetPreviewMesh) {
		TargetPreviewMesh->Disconnect();
		TargetPreviewMesh = nullptr;
	}
	if (TextPreviewMesh) {
		TextPreviewMesh->Disconnect();
		TextPreviewMesh = nullptr;
	}

	if (TextComponentActor) {
		TextComponentActor->Destroy();
		TextComponentActor = nullptr;
		TextComponent = nullptr;
	}

	if (ShutdownType == EToolShutdownType::Accept)
	{
		TArray<int> RemoveTris = TextROI.Array();

		FDynamicMeshChangeTracker ChangeTracker(&ResultMesh);
		ChangeTracker.BeginChange();
		ChangeTracker.SaveTriangles(RemoveTris, true);

		TSet<int> MergeEdges;

		FMeshRegionBoundaryLoops RemoveBorder(&ResultMesh, RemoveTris);
		for (auto& loop : RemoveBorder.Loops) 
			MergeEdges.Append(loop.Edges);
		for (int eid : MergeEdges) {
			FIndex2i EdgeV = ResultMesh.GetEdgeV(eid);
			ChangeTracker.SaveVertexOneRingTriangles(EdgeV.A, true);
			ChangeTracker.SaveVertexOneRingTriangles(EdgeV.B, true);
		}

		FDynamicMeshEditor Editor(&ResultMesh);
		Editor.RemoveTriangles(RemoveTris, true);

		TArray<FIndex2i> InsertBorder;
		for (int eid : InsertMesh.BoundaryEdgeIndicesItr()) {
			int tid = InsertMesh.GetEdgeT(eid).A;
			FIndex3i TriE = InsertMesh.GetTriEdges(tid);
			int j = TriE.IndexOf(eid);
			check(j >= 0);
			InsertBorder.Add(FIndex2i(tid, j));
		}

		FMeshIndexMappings TempMappings;
		Editor.AppendMesh(&InsertMesh, TempMappings);

		for (FIndex2i BorderTriEdge : InsertBorder) {
			int NewTID = TempMappings.GetNewTriangle(BorderTriEdge.A);
			FIndex3i TriE = ResultMesh.GetTriEdges(NewTID);
			int NewEID = TriE[BorderTriEdge.B];
			MergeEdges.Add(NewEID);
		}

		FMergeCoincidentMeshEdges Merge(&ResultMesh);
		Merge.EdgesToMerge = &MergeEdges;
		Merge.Apply();

		TUniquePtr<FMeshChange> MeshEditChange = MakeUnique<FMeshChange>(ChangeTracker.EndChange());

		TargetMeshSO->EditMesh([&](FDynamicMesh3& Mesh) {
			Mesh = MoveTemp(ResultMesh);
		});

		FText Message = LOCTEXT("ApplyResult", "Add 3D Text");
		GS::BeginChanges(Message);
		GS::AddChange(TargetMeshSO, MoveTemp(MeshEditChange), Message, true);
		GS::EndChanges();
	}

	TargetMeshSO->SetVisible(true);

	UInteractiveTool::Shutdown(ShutdownType);
}


#undef LOCTEXT_NAMESPACE

