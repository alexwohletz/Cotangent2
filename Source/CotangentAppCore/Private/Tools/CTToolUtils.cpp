#include "Tools/CTToolUtils.h"

#include "MeshScene/GSSceneSubsystem.h"
#include "MeshScene/DynamicMeshSO.h"

#include "PreviewMesh.h"
#include "Drawing/MeshWireframeComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "ToolSetupUtil.h"

#include "Materials/MaterialInstanceDynamic.h"

using namespace GS;
using namespace UE::Geometry;


GS::ECurrentMeshSOTargetState GS::GetCurrentMeshTargetState(int* NumMeshesOut)
{
	UDynamicMeshSO* SingleSelection = GetSingleTargetMeshSO();
	if (SingleSelection != nullptr) {
		if (NumMeshesOut) *NumMeshesOut = 1;
		if (SingleSelection->HasCurrentElementSelection())
			return ECurrentMeshSOTargetState::SingleMeshWithSelection;
		else
			return ECurrentMeshSOTargetState::SingleMesh;
	}

	UGSSceneSubsystem* Scene = UGSSceneSubsystem::Get();
	if (Scene->HasSelection()) {
		int NumMeshes = 0;
		for (auto SO : Scene->GetSelectionRef()) {
			if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(SO))
				NumMeshes++;
		}
		if (NumMeshesOut) *NumMeshesOut = NumMeshes;
		if (NumMeshes > 1)
			return ECurrentMeshSOTargetState::MultipleMeshes;
	}

	if (NumMeshesOut) *NumMeshesOut = 0;
	return ECurrentMeshSOTargetState::NoMeshes;
}


UDynamicMeshSO* GS::GetSingleTargetMeshSO()
{
	UGSSceneSubsystem* Scene = UGSSceneSubsystem::Get();
	if (Scene->HasSelection()) {
		auto& Selection = Scene->GetSelectionRef();
		if (Selection.Num() != 1)
			return nullptr;
		if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(Selection[0]))
			return MeshSO;
	}
	else if (Scene->GetAllObjectsRef().Num() == 1)
	{
		// allow tool to start if there is only a single mesh in the scene, even if it's not selected
		// Note that FToolBuilderState has the associated Actor already selected, via the same logic.
		// But it doesn't select the SO. Possibly should generalize this behavior upwards, though.
		if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(Scene->GetAllObjectsRef()[0])) {
			UGSSceneSubsystem::Get()->SetSelected(MeshSO, false, true);
			return MeshSO;
		}
	}
	return nullptr;
}


TArray<UDynamicMeshSO*> GS::GetTargetMeshSOs()
{
	UDynamicMeshSO* SingleSelection = GetSingleTargetMeshSO();
	if (SingleSelection != nullptr)
		return { SingleSelection };

	TArray<UDynamicMeshSO*> Multi;
	UGSSceneSubsystem* Scene = UGSSceneSubsystem::Get();
	if (Scene->HasSelection()) {
		for (auto SO : Scene->GetSelectionRef()) {
			if (UDynamicMeshSO* MeshSO = Cast<UDynamicMeshSO>(SO))
				Multi.Add(MeshSO);
		}
	}
	return Multi;
}


UMaterialInterface* GS::GetStandardSectionPlaneMaterial()
{
	return UGSSceneSubsystem::Get()->SectionPlaneMaterial;
}






class FPreviewMeshWireframeSource : public IMeshWireframeSource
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
class FPreviewMeshWireframeSourceProvider : public IMeshWireframeSourceProvider
{
public:
	UPreviewMesh* PreviewMesh = nullptr;

	virtual void AccessMesh(TFunctionRef<void(const IMeshWireframeSource&)> ProcessingFunc) override {
		PreviewMesh->ProcessMesh([&](const FDynamicMesh3& Mesh) {
			FPreviewMeshWireframeSource WireframeSource;
			WireframeSource.Mesh = &Mesh;
			ProcessingFunc(WireframeSource);
		});
	}
};


UMeshWireframeComponent* GS::CreateWireframeComponentForPreview(UPreviewMesh* PreviewMesh)
{
	AActor* ParentActor = PreviewMesh->GetActor();
	UDynamicMeshComponent* DMComponent = Cast<UDynamicMeshComponent>(PreviewMesh->GetRootComponent());

	UMeshWireframeComponent* WireframeComponent = NewObject<UMeshWireframeComponent>(ParentActor);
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

	auto WireframeSourceProvider = MakeShared<FPreviewMeshWireframeSourceProvider>();
	WireframeSourceProvider->PreviewMesh = PreviewMesh;
	WireframeComponent->SetWireframeSourceProvider(WireframeSourceProvider);

	WireframeComponent->SetVisibility(true);

	return WireframeComponent;
}