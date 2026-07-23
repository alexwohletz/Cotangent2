#include "MeshScene/ModelGridSO.h"

#include "Components/DynamicMeshComponent.h"

#include "GridActor/ModelGridActor.h"
#include "GridActor/ModelGridComponent.h"
#include "GridActor/UGSModelGrid.h"
#include "ModelGrid/ModelGrid.h"
#include "ModelGrid/ModelGridCollision.h"

#include "TransformTypes.h"


using namespace GS;
using namespace UE::Geometry;


UModelGridSO::UModelGridSO()
{

}


AActor* UModelGridSO::GetActor()
{
	return GridActor;
}
UMeshComponent* UModelGridSO::GetMeshComponent()
{
	return GridActor->GetPreviewMeshComponent();
}




void UModelGridSO::SetAllMaterials(UMaterialInterface* SetToMaterial)
{
	GridActor->GetGridComponent()->SetMaterial(0, SetToMaterial);
}

void UModelGridSO::SetToHighlightMaterial(UMaterialInterface* Material) 
{
	GridActor->GetPreviewMeshComponent()->SetOverrideRenderMaterial(Material);
}

void UModelGridSO::ClearHighlightMaterial()
{
	GridActor->GetPreviewMeshComponent()->ClearOverrideRenderMaterial();
}


void UModelGridSO::Initialize(UWorld* TargetWorld)
{
	FActorSpawnParameters SpawnInfo;
	GridActor = TargetWorld->SpawnActor<AGSModelGridActor>(FVector::ZeroVector, FRotator(0, 0, 0), SpawnInfo);
	GridActor->SetPreviewMeshCollisionMode(EModelGridMeshCollisionMode::NoCollision);
	GridActor->GetGridComponent()->SetGridCollisionMode(EModelGridComponentCollisionMode::GridCollider);

	// listen for changes
	GridActor->GetGridComponent()->OnModelGridChanged().AddUObject(this, &UModelGridSO::OnGridExternalUpdate);

	//GetTypedActor()->SourceType = EDynamicMeshActorSourceType::ExternallyGenerated;
	//GetTypedActor()->CollisionMode = EDynamicMeshActorCollisionMode::ComplexAsSimpleAsync;
}

void UModelGridSO::Initialize(UWorld* TargetWorld, GS::ModelGrid&& InitialGrid)
{
	this->Initialize(TargetWorld);

	GridActor->GetGridComponent()->GetGrid()->EditGrid([&](ModelGrid& EditGrid) {
		EditGrid = MoveTemp(InitialGrid);
	});

}

void UModelGridSO::ReplaceGrid(GS::ModelGrid&& NewGrid)
{
	GridActor->GetGridComponent()->GetGrid()->EditGrid([&](ModelGrid& EditGrid) {
		EditGrid = MoveTemp(NewGrid);
	});
}


void UModelGridSO::OnGridExternalUpdate(UGSModelGridComponent* Component, UGSModelGrid* Grid)
{
	// anything?	
}


FBox UModelGridSO::GetBounds() const
{
	if (GridActor == nullptr)
		return Super::GetBounds();

	FVector Origin, Extent;
	GridActor->GetActorBounds(false, Origin, Extent);
	return FBox(Origin - Extent, Origin + Extent);
}


bool UModelGridSO::IntersectRay(const FRay& WorldRay, FGSHitResult& HitResult, double MaxDistance)
{
	if (!GetActor()) return false;		// this can happen if the Actor gets deleted but the SO does not. Bad situation but avoids crash...

	FTransformSRT3d ActorToWorld(GetActor()->GetActorTransform());
	FRay3d LocalRay = ActorToWorld.InverseTransformRay(WorldRay);
	HitResult.bIsHit = false;

	double LocalRayParam; Vector3d LocalHitFaceNormal; Vector3i HitCellIndex;
	bool bHit = false;
	GridActor->GetGridComponent()->ProcessGridCollider([&](const GS::ModelGridCollider& Collider)
	{
		bHit = Collider.FindNearestHitCell((Ray3d)LocalRay, LocalRayParam, LocalHitFaceNormal, HitCellIndex);
	});
	if (!bHit)
		return false;

	FVector LocalHitPoint = LocalRay.PointAt(LocalRayParam);
	HitResult.HitPoint = ActorToWorld.TransformPosition(LocalHitPoint);
	HitResult.HitDistance = Distance(LocalHitPoint, HitResult.HitPoint);
	if (MaxDistance > 0 && HitResult.HitDistance > MaxDistance)
		return false;

	HitResult.bIsHit = true;
	HitResult.WorldRay = WorldRay;
	HitResult.HitElementID = -1;  // todo utility to pack cell index into an int  (and maybe include facegroup?)
	HitResult.HitNormal = ActorToWorld.TransformNormal((FVector)LocalHitFaceNormal);
	HitResult.HitBaryCoords = FVector::One() / 3.0;
	return true;
}
