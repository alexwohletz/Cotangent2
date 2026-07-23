#include "MeshScene/DynamicMeshSO.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "MeshDescriptionToDynamicMesh.h"
#include "DynamicMeshToMeshDescription.h"
#include "Selections/GeometrySelectionUtil.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"

#include "Drawing/MeshWireframeComponent.h"
#include "ToolSetupUtil.h"

#include "Utility/GSUEMeshUtil.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/GSMaterial.h"


using namespace UE::Geometry;

UDynamicMeshSO::UDynamicMeshSO()
{
	ObjectName = FGSObjectName(TEXT("Mesh"));

	if (!SourceMesh)
	{
		SourceMesh = MakeUnique<FDynamicMesh3>();
	}
	if (!MeshAABBTree)
	{
		MeshAABBTree = MakeUnique<FDynamicMeshAABBTree3>();
	}

	UMaterialInterface* DefaultMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
	Materials.Add(DefaultMaterial);
}


UGSSceneObject* UDynamicMeshSO::TryDuplicate() const
{
	FDynamicMesh3 MeshCopy(*SourceMesh);
	// a bit weird to call back to scene like this...
	UDynamicMeshSO* Copy = UGSSceneSubsystem::Get()->CreateNewMeshSceneObject([&](UDynamicMeshSO& NewSO) {
		NewSO.Initialize( UGSSceneSubsystem::Get()->TargetWorld, MoveTemp(MeshCopy) );
		NewSO.SetTransform(this->GetTransform());
		NewSO.EditName([&](FGSObjectName& Name) {
			Name = this->ObjectName.MakeNew();
		});
	}, -1, false);
	return Copy;
}


void UDynamicMeshSO::InitializeActor(UWorld* TargetWorld)
{
	FActorSpawnParameters SpawnInfo;
	MeshActor = TargetWorld->SpawnActor<ADynamicMeshActor>(FVector::ZeroVector, FRotator(0, 0, 0), SpawnInfo);
	UDynamicMeshComponent* DMComponent = MeshActor->GetDynamicMeshComponent();

	DMComponent->SetComplexAsSimpleCollisionEnabled(false);
	DMComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// listen for changes
	DMComponent->OnMeshChanged.AddLambda([this]() {
		OnExternalDynamicMeshComponentUpdate();
	});

	DMComponent->SetEnableFlatShading(true);
	DMComponent->SetColorOverrideMode(EDynamicMeshComponentColorOverrideMode::Polygroups);

#ifdef USING_GSENGINE
	DMComponent->SetEnableBarycentricUVChannel(true, 1);

	// disable automatic switching to a VertexColor material for Polygroup/VertexColor color override modes.
	// We will use our own materials for this (maybe cotangent-specific?)
	DMComponent->SetEnableColorOverrideModeMaterial(false);
#endif

	InitializeWireframeComponent();
}


void UDynamicMeshSO::Initialize(UWorld* TargetWorld, const FMeshDescription* InitialMeshDescription)
{
	InitializeActor(TargetWorld);
	UpdateSourceMesh(InitialMeshDescription);

	GetMeshComponent()->EditMesh([&](FDynamicMesh3& MeshToEdit) {
		MeshToEdit = *SourceMesh;
	});

	UpdateComponentMaterials(false);
}

void UDynamicMeshSO::Initialize(UWorld* TargetWorld, const FDynamicMesh3* InitialMesh)
{
	InitializeActor(TargetWorld);

	ReplaceSourceMesh(InitialMesh);
	MeshAABBTree->SetMesh(SourceMesh.Get(), true);

	GetMeshComponent()->EditMesh([&](FDynamicMesh3& MeshToEdit) {
		MeshToEdit = *SourceMesh;
	});
	UpdateWireframeComponent();

	UpdateComponentMaterials(false);
}

void UDynamicMeshSO::Initialize(UWorld* TargetWorld, FDynamicMesh3&& InitialMesh)
{
	InitializeActor(TargetWorld);

	ReplaceSourceMesh(MoveTemp(InitialMesh));
	MeshAABBTree->SetMesh(SourceMesh.Get(), true);

	GetMeshComponent()->EditMesh([&](FDynamicMesh3& MeshToEdit) {
		MeshToEdit = *SourceMesh;
	});
	UpdateWireframeComponent();

	UpdateComponentMaterials(false);
}


void UDynamicMeshSO::OnExternalDynamicMeshComponentUpdate()
{
	const FDynamicMesh3* ComponentMesh = GetMeshComponent()->GetMesh();
	ReplaceSourceMesh(ComponentMesh);
	MeshAABBTree->SetMesh(SourceMesh.Get(), true);
	UpdateWireframeComponent();
}


//void UDynamicMeshSO::SetTransform(FTransform Transform)
//{
//	GetActor()->SetActorTransform(Transform);
//}


AActor* UDynamicMeshSO::GetActor()
{
	return MeshActor;
}

ADynamicMeshActor* UDynamicMeshSO::GetTypedActor()
{
	return MeshActor;
}


UDynamicMeshComponent* UDynamicMeshSO::GetMeshComponent()
{
	return (MeshActor) ? MeshActor->GetDynamicMeshComponent() : nullptr;
}

void UDynamicMeshSO::ProcessMesh(TFunctionRef<void(const UE::Geometry::FDynamicMesh3&)> ProcessFunc) const
{
	ProcessFunc(*SourceMesh);
}
void UDynamicMeshSO::ProcessMesh(TFunctionRef<void(const FDynamicMesh3&, const FDynamicMeshAABBTree3& AABBTree)> ProcessFunc) const
{
	ProcessFunc(*SourceMesh, *MeshAABBTree);
}

void UDynamicMeshSO::EditMesh(TFunctionRef<void(FDynamicMesh3&)> EditFunc)
{
	EditFunc(*SourceMesh);
	MeshAABBTree->SetMesh(SourceMesh.Get(), true);
	GetMeshComponent()->EditMesh([&](FDynamicMesh3& MeshToEdit) {
		MeshToEdit = *SourceMesh;
	});
	UpdateWireframeComponent();
}


//void UDynamicMeshSO::CopyMaterialsFromComponent()
//{
//	UMeshComponent* Component = GetMeshComponent();
//	int32 NumMaterials = Component->GetNumMaterials();
//	if (NumMaterials == 0)
//	{
//		Materials = { UMaterial::GetDefaultMaterial(MD_Surface) };
//	}
//	else
//	{
//		Materials.SetNum(NumMaterials);
//		for (int32 k = 0; k < NumMaterials; ++k)
//		{
//			Materials[k] = Component->GetMaterial(k);
//		}
//	}
//}


void UDynamicMeshSO::SetAllMaterials(UMaterialInterface* SetToMaterial)
{
	int32 NumMaterials = Materials.Num();
	for (int32 k = 0; k < NumMaterials; ++k)
	{
		Materials[k] = SetToMaterial;
	}
	UpdateComponentMaterials(true);
}


void UDynamicMeshSO::SetToHighlightMaterial(UMaterialInterface* Material)
{
	GetMeshComponent()->SetOverrideRenderMaterial(Material);
	CurOverrideMaterial = Material;
}

void UDynamicMeshSO::ClearHighlightMaterial()
{
	GetMeshComponent()->ClearOverrideRenderMaterial();
	CurOverrideMaterial = nullptr;
}

void UDynamicMeshSO::PushOverrideMaterial(UMaterialInterface* NewOverrideMaterial)
{
	OverrideMaterialStack.Push(CurOverrideMaterial);
	GetMeshComponent()->SetOverrideRenderMaterial(NewOverrideMaterial);
}
void UDynamicMeshSO::PopOverrideMaterial()
{
	if (ensure(OverrideMaterialStack.Num() > 0))
	{
		UMaterialInterface* PoppedMat = OverrideMaterialStack.Pop();
		if ( PoppedMat != nullptr )
			GetMeshComponent()->SetOverrideRenderMaterial(PoppedMat);
		else
			GetMeshComponent()->ClearOverrideRenderMaterial();
	}
}


void UDynamicMeshSO::SetEnableSelectionHighlight(bool bEnabled)
{
	if (UMeshComponent* Component = GetMeshComponent())
	{
		Component->SetCustomPrimitiveDataFloat(0, bEnabled ? 1.0f : 0.0f);
	}
}


void UDynamicMeshSO::SetMaterialSet(UGSMaterialSet* NewMaterialSet)
{
	MaterialSet = NewMaterialSet;

	if (MaterialSet == nullptr)
	{
		ClearMaterialSet();
		return;
	}

	const int32 NumGSMaterials = MaterialSet->Materials.Num();
	Materials.SetNum(NumGSMaterials);
	UMaterialInterface* DefaultMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
	for (int32 k = 0; k < NumGSMaterials; ++k)
	{
		UGSMaterial* GSMat = MaterialSet->Materials[k];
		UMaterialInterface* NewMat = (GSMat != nullptr)
			? UGSSceneSubsystem::Get()->CreateMaterialInstance(GSMat)
			: nullptr;
		Materials[k] = (NewMat != nullptr) ? NewMat : DefaultMaterial;
	}

	UpdateComponentMaterials(true, /*bResizeComponentMaterials=*/true);
}
UGSMaterialSet* UDynamicMeshSO::GetMaterialSet() const
{
	return MaterialSet;
}
void UDynamicMeshSO::ClearMaterialSet()
{
	MaterialSet = nullptr;
	Materials.Reset();
	Materials.Add(UMaterial::GetDefaultMaterial(MD_Surface));
	UpdateComponentMaterials(true, /*bResizeComponentMaterials=*/true);
}


void UDynamicMeshSO::SetShowBoundaries(bool bEnabled)
{
	if (WireframeComponent)
		WireframeComponent->SetVisibility(bEnabled);
}


void UDynamicMeshSO::UpdateComponentMaterials(bool bForceRefresh, bool bResizeComponentMaterials)
{
	UMaterialInterface* DefaultMaterial = UMaterial::GetDefaultMaterial(MD_Surface);

	UMeshComponent* Component = GetMeshComponent();
	if (!Component) return;

	if (bResizeComponentMaterials)
	{
		// Drop any existing override slots so the resulting count matches Materials exactly.
		Component->EmptyOverrideMaterials();
	}

	const int32 NumMaterials = bResizeComponentMaterials
		? FMath::Max(1, Materials.Num())
		: FMath::Max(1, Component->GetNumMaterials());
	for (int32 k = 0; k < NumMaterials; ++k)
	{
		UMaterialInterface* SetMaterial = (k < Materials.Num()) ? Materials[k] : DefaultMaterial;
		Component->SetMaterial(k, SetMaterial);
	}

	if (bForceRefresh)
	{
		MeshActor->GetDynamicMeshComponent()->NotifyMeshUpdated();
	}
}



void UDynamicMeshSO::UpdateSourceMesh(const FMeshDescription* MeshDescriptionIn)
{
	FMeshDescriptionToDynamicMesh Converter;
	FDynamicMesh3 TmpMesh;
	Converter.Convert(MeshDescriptionIn, TmpMesh);
	ReplaceSourceMesh(MoveTemp(TmpMesh));

	MeshAABBTree->SetMesh(SourceMesh.Get(), true);
	UpdateWireframeComponent();
}


void UDynamicMeshSO::ReplaceSourceMesh(const FDynamicMesh3* CopyMesh)
{
	FDynamicMesh3 TmpMesh;
	TmpMesh = *CopyMesh;
	ReplaceSourceMesh(MoveTemp(TmpMesh));
}

void UDynamicMeshSO::ReplaceSourceMesh(FDynamicMesh3&& MoveMesh)
{
	*SourceMesh = MoveTemp(MoveMesh);
}


FBox UDynamicMeshSO::GetBounds() const
{
	if (!SourceMesh || MeshActor == nullptr)
		return Super::GetBounds();

	FVector Origin, Extent;
	MeshActor->GetActorBounds(false, Origin, Extent);
	return FBox(Origin-Extent, Origin+Extent);
}


bool UDynamicMeshSO::IntersectRay(const FRay& WorldRay, FGSHitResult& HitResult, double MaxDistance)
{
	if (!ensure(SourceMesh)) return false;
	if (!GetActor()) return false;		// this can happen if the Actor gets deleted but the SO does not. Bad situation but avoids crash...

	FTransformSRT3d ActorToWorld(GetActor()->GetActorTransform());
	FRay3d LocalRay = ActorToWorld.InverseTransformRay(WorldRay);
	IMeshSpatial::FQueryOptions QueryOptions;
	if (MaxDistance > 0)
	{
		QueryOptions.MaxDistance = MaxDistance;
	}
	int HitTriID = MeshAABBTree->FindNearestHitTriangle(LocalRay, QueryOptions);
	if (SourceMesh->IsTriangle(HitTriID))
	{
		FIntrRay3Triangle3d IntrQuery = TMeshQueries<FDynamicMesh3>::TriangleIntersection(*SourceMesh, HitTriID, LocalRay);
		if (IntrQuery.IntersectionType == EIntersectionType::Point)
		{
			HitResult.bIsHit = true;
			HitResult.WorldRay = WorldRay;
			HitResult.HitElementID = HitTriID;
			HitResult.HitDistance = IntrQuery.RayParameter;
			HitResult.HitPoint = ActorToWorld.TransformPosition(LocalRay.PointAt(IntrQuery.RayParameter));
			HitResult.HitNormal = ActorToWorld.TransformNormal(IntrQuery.Triangle.Normal());
			HitResult.HitBaryCoords = IntrQuery.TriangleBaryCoords;
			return true;
		}
	}
	return false;
}





void UDynamicMeshSO::EnableElementSelection()
{
	if (bSelectionSupportEnabled) return;

	if (UDynamicMeshComponent* DMC = MeshActor->GetDynamicMeshComponent()) {
		DMC->EnableSecondaryTriangleBuffers(
			[this](const FDynamicMesh3* Mesh, int TriID) { return this->IsTriSelectedFunc(Mesh, TriID); });

		// maybe should not get this so directly...
		UMaterialInterface* SelectionMaterial = UGSSceneSubsystem::Get()->MeshSelectionMaterial;
		DMC->SetSecondaryRenderMaterial(SelectionMaterial);

		DMC->FastNotifySecondaryTrianglesChanged();

		bSelectionSupportEnabled = true;
	}

}

TUniquePtr<FToolCommandChange> UDynamicMeshSO::DisableElementSelection()
{
	TUniquePtr<FToolCommandChange> ChangeResult = TUniquePtr<FToolCommandChange>();
	if (!bSelectionSupportEnabled)
		return ChangeResult;

	if (!MeshSelection.IsEmpty()) {
		TUniquePtr<FDynamicMeshSOSelectionChange> Change = MakeUnique<FDynamicMeshSOSelectionChange>();
		for (uint64 gid : MeshSelection.Selection) 
			Change->OldSelection.Add(FGeoSelectionID(gid));
		Change->NewSelection.Empty();
		MeshSelection.Reset();
		ChangeResult = MoveTemp(Change);
	}

	if (UDynamicMeshComponent* DMC = MeshActor->GetDynamicMeshComponent()) {
		DMC->DisableSecondaryTriangleBuffers();
		DMC->FastNotifySecondaryTrianglesChanged();
		bSelectionSupportEnabled = false;
	}

	return MoveTemp(ChangeResult);
}

bool UDynamicMeshSO::IsTriSelectedFunc(const FDynamicMesh3* Mesh, int TriID) const
{
	FGeoSelectionID triGID = FGeoSelectionID::MeshTriangle(TriID);
	return MeshSelection.Selection.Contains(triGID.Encoded());
}

bool UDynamicMeshSO::IsSelected(int TriangleID) const
{
	return IsTriSelectedFunc(SourceMesh.Get(), TriangleID);	
}


TUniquePtr<FToolCommandChange> UDynamicMeshSO::ClearCurrentElementSelection()
{
	if (MeshSelection.IsEmpty())
		return TUniquePtr<FToolCommandChange>();

	TArray<FGeoSelectionID> CurSelection;
	for (uint64 gid : MeshSelection.Selection)
		CurSelection.Add(FGeoSelectionID(gid));
	MeshSelection.Reset();

	TUniquePtr<FDynamicMeshSOSelectionChange> change = MakeUnique<FDynamicMeshSOSelectionChange>();
	change->OldSelection = MoveTemp(CurSelection);

	if (UDynamicMeshComponent* DMC = MeshActor->GetDynamicMeshComponent())
		DMC->FastNotifySecondaryTrianglesChanged();

	return MoveTemp(change);
}


void UDynamicMeshSO::UpdateElementSelection(TArrayView<int> Triangles, bool bRemove)
{
	for (int tid : Triangles) {
		if (SourceMesh->IsTriangle(tid)) {
			FGeoSelectionID triGID = FGeoSelectionID::MeshTriangle(tid);
			if (bRemove)
				MeshSelection.Selection.Remove(triGID.Encoded());
			else
				MeshSelection.Selection.Add(triGID.Encoded());
		}
	}
	if (UDynamicMeshComponent* DMC = MeshActor->GetDynamicMeshComponent())
		DMC->FastNotifySecondaryTrianglesChanged();
}

void UDynamicMeshSO::UpdateElementSelection(const TSet<int>& Triangles, bool bRemove)
{
	for (int tid : Triangles) {
		if (SourceMesh->IsTriangle(tid)) {
			FGeoSelectionID triGID = FGeoSelectionID::MeshTriangle(tid);
			if (bRemove)
				MeshSelection.Selection.Remove(triGID.Encoded());
			else
				MeshSelection.Selection.Add(triGID.Encoded());
		}
	}
	if (UDynamicMeshComponent* DMC = MeshActor->GetDynamicMeshComponent())
		DMC->FastNotifySecondaryTrianglesChanged();
}


void UDynamicMeshSO::BeginElementSelectionChange()
{
	InitialSelection.Reset();
	for (uint64 gid : MeshSelection.Selection) 
		InitialSelection.Add( FGeoSelectionID(gid) );
}
TUniquePtr<FDynamicMeshSOSelectionChange> UDynamicMeshSO::EndElementSelectionChange()
{
	TArray<FGeoSelectionID> EndSelection;
	for (uint64 gid : MeshSelection.Selection) 
		EndSelection.Add( FGeoSelectionID(gid) );

	TUniquePtr<FDynamicMeshSOSelectionChange> change = MakeUnique<FDynamicMeshSOSelectionChange>();
	change->OldSelection = MoveTemp(InitialSelection);
	change->NewSelection = MoveTemp(EndSelection);
	InitialSelection.Reset();

	return change;
}
void UDynamicMeshSO::InternalUpdateElementSelection(const TArray<FGeoSelectionID>& NewSelection)
{
	MeshSelection.Reset();
	for ( FGeoSelectionID gid : NewSelection ) 
		MeshSelection.Selection.Add(gid.Encoded());
	if (UDynamicMeshComponent* DMC = MeshActor->GetDynamicMeshComponent())
		DMC->FastNotifySecondaryTrianglesChanged();
}


void UDynamicMeshSO::GetSelectedTriangles(TArray<int>& TriangleIDs) const
{
	EnumerateSelectionTriangles(MeshSelection, *SourceMesh, [&](int32 TriangleID) {
		TriangleIDs.Add(TriangleID);
	});
}



class FDynamicMeshSOWireframeSource : public IMeshWireframeSource
{
public:
	const FDynamicMesh3* Mesh = nullptr;

	virtual bool IsValid() const { return Mesh != nullptr; }

	virtual FBoxSphereBounds GetBounds() const
	{
		FAxisAlignedBox3d Bounds = Mesh->GetBounds();
		return (Bounds.IsEmpty()) ? FBoxSphereBounds(EForceInit::ForceInit) : FBoxSphereBounds((FBox)Bounds);
	}

	virtual FVector GetVertex(int32 Index) const {
		return Mesh->GetVertex(Index);
	}
	virtual int32 GetEdgeCount() const {
		return Mesh->EdgeCount();
	}
	virtual int32 GetMaxEdgeIndex() const {
		return Mesh->MaxEdgeID();
	}
	virtual bool IsEdge(int32 Index) const {
		return Mesh->IsEdge(Index);
	}
	virtual void GetEdge(int32 EdgeIndex, int32& VertIndexAOut, int32& VertIndexBOut, EMeshEdgeType& TypeOut) const
	{
		FIndex2i EdgeV = Mesh->GetEdgeV(EdgeIndex);
		VertIndexAOut = EdgeV.A;
		VertIndexBOut = EdgeV.B;
		int32 EdgeType = (int32)EMeshEdgeType::Regular;
		if (Mesh->IsBoundaryEdge(EdgeIndex))
		{
			EdgeType |= (int32)EMeshEdgeType::MeshBoundary;
		}
		// don't care about seams for now
		TypeOut = (EMeshEdgeType)EdgeType;
	}
};
class FTempDynamicMeshSOWireframeSourceProvider : public IMeshWireframeSourceProvider
{
public:
	UDynamicMeshSO* Owner = nullptr;

	virtual void AccessMesh(TFunctionRef<void(const IMeshWireframeSource&)> ProcessingFunc) override {
		Owner->ProcessMesh( [&](const FDynamicMesh3& Mesh) {
			FDynamicMeshSOWireframeSource WireframeSource;
			WireframeSource.Mesh = &Mesh;
			ProcessingFunc(WireframeSource);
		});
	}
};


void UDynamicMeshSO::InitializeWireframeComponent()
{
	UDynamicMeshComponent* DMComponent = MeshActor->GetDynamicMeshComponent();
	this->WireframeComponent = NewObject<UMeshWireframeComponent>(MeshActor);
	WireframeComponent->SetupAttachment(DMComponent);
	WireframeComponent->RegisterComponent();
	WireframeComponent->SetLineMaterial(ToolSetupUtil::GetDefaultLineComponentMaterial(nullptr));

	WireframeComponent->bEnableWireframe = false;
	WireframeComponent->bEnableUVSeams = false;
	WireframeComponent->bEnableNormalSeams = WireframeComponent->bEnableTangentSeams = false;
	WireframeComponent->bEnableColorSeams = false;
	WireframeComponent->bEnableBoundaryEdges = true;
	WireframeComponent->BoundaryEdgeColor = FColor(15, 15, 200);
	WireframeComponent->BoundaryEdgeThickness = 4.0f;

	auto WireframeSourceProvider = MakeShared<FTempDynamicMeshSOWireframeSourceProvider>();
	WireframeSourceProvider->Owner = this;
	WireframeComponent->SetWireframeSourceProvider(WireframeSourceProvider);

	WireframeComponent->SetVisibility(false);
}

void UDynamicMeshSO::UpdateWireframeComponent()
{
	// this recomputes bounds which we already know from the AABBTree... 
	// (in general this wireframe component is not ideal for our usage)
	WireframeComponent->UpdateWireframe();
}





void UDynamicMeshSO::ApplyChange(const FMeshChange* Change, bool bRevert)
{
	EditMesh([&](FDynamicMesh3& MeshToEdit) {
		Change->ApplyChangeToMesh(&MeshToEdit, bRevert);
	});
}


void FDynamicMeshSOSelectionChange::Apply(UObject* Object)
{
	if (UDynamicMeshSO* SO = Cast<UDynamicMeshSO>(Object))
		SO->InternalUpdateElementSelection(NewSelection);
}
void FDynamicMeshSOSelectionChange::Revert(UObject* Object)
{
	if (UDynamicMeshSO* SO = Cast<UDynamicMeshSO>(Object))
		SO->InternalUpdateElementSelection(OldSelection);
}