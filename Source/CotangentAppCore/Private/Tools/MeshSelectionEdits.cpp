#include "Tools/MeshSelectionEdits.h"

#include "GSToolsSystem.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "Selections/GeometrySelection.h"
#include "Selections/GeometrySelectionUtil.h"
#include "Selections/MeshConnectedComponents.h"
#include "Selections/MeshFaceSelection.h"
#include "MeshBoundaryLoops.h"
#include "DynamicMeshEditor.h"
#include "Changes/MeshChange.h"


using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "GSMeshSelecitonEdits"

bool GS::DeleteSelectedTriangles(UDynamicMeshSO* MeshSO)
{
	if (MeshSO->HasCurrentElementSelection() == false)
		return false;

	TArray<int> TrisToDelete;
	MeshSO->GetSelectedTriangles(TrisToDelete);

	bool bCanDelete = true;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		if (TrisToDelete.Num() == Mesh.TriangleCount())
			bCanDelete = false;
	});
	if (!bCanDelete)
		return false;

	GS::BeginChanges(LOCTEXT("DeleteSelectedTriangles", "Delete Selected Triangles"));

	// clear existing selection
	TUniquePtr<FToolCommandChange> ClearSelectionChange = MeshSO->ClearCurrentElementSelection();
	if (ClearSelectionChange.IsValid())  {
		GS::AddChange(MeshSO, MoveTemp(ClearSelectionChange),
			LOCTEXT("ClearSelection", "Clear Selection"), false);
	}

	TUniquePtr<FMeshChange> EditChange;
	MeshSO->EditMesh([&](FDynamicMesh3& Mesh) {
		FDynamicMeshChangeTracker ChangeTracker(&Mesh);
		ChangeTracker.BeginChange();

		FDynamicMeshEditor Editor(&Mesh);
		Editor.RemoveTriangles(TrisToDelete, true, [&ChangeTracker](int TriangleID) { ChangeTracker.SaveTriangle(TriangleID, true); });

		// how to compact as a change?
		EditChange = MakeUnique<FMeshChange>(ChangeTracker.EndChange());
	});

	GS::AddChange(MeshSO, MoveTemp(EditChange),LOCTEXT("Delete Triangles", "Delete Triangles"), true);
	GS::EndChanges();

	return true;
}


bool GS::DisconnectSelectedTriangles(UDynamicMeshSO* MeshSO)
{
	if (MeshSO->HasCurrentElementSelection() == false)
		return false;

	TArray<int> TrisToSeparate;
	MeshSO->GetSelectedTriangles(TrisToSeparate);

	bool bCanSeparate = true;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		if (TrisToSeparate.Num() == Mesh.TriangleCount())
			bCanSeparate = false;
	});
	if (!bCanSeparate)
		return false;

	GS::BeginChanges(LOCTEXT("DisconnectTriangles", "Disconnect Triangles"));

	TUniquePtr<FMeshChange> EditChange;
	MeshSO->EditMesh([&](FDynamicMesh3& Mesh) {
		FDynamicMeshChangeTracker ChangeTracker(&Mesh);
		ChangeTracker.BeginChange();

		// actually only need to save along border edges...
		for ( int tid : TrisToSeparate ) {
			ChangeTracker.SaveTriangle(tid, true);
		}

		FDynamicMeshEditor Editor(&Mesh);
		Editor.DisconnectTriangles(TrisToSeparate, false);

		// how to compact as a change?
		EditChange = MakeUnique<FMeshChange>(ChangeTracker.EndChange());
	});

	GS::AddChange(MeshSO, MoveTemp(EditChange), LOCTEXT("DisconnectTriangles", "Disconnect Triangles"), true);
	GS::EndChanges();

	return true;
}

bool GS::SeparateSelectedTriangles(UDynamicMeshSO* MeshSO)
{
	if (MeshSO->HasCurrentElementSelection() == false)
		return false;

	TArray<int> TrisToSeparate;
	MeshSO->GetSelectedTriangles(TrisToSeparate);

	bool bCanSeparate = true;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		if (TrisToSeparate.Num() == Mesh.TriangleCount())
			bCanSeparate = false;
	});
	if (!bCanSeparate)
		return false;

	GS::BeginChanges(LOCTEXT("SeparateTriangles", "Separate Triangles"));

	FDynamicMesh3 NewMesh;
	TUniquePtr<FMeshChange> EditChange;
	MeshSO->EditMesh([&](FDynamicMesh3& Mesh) {
		FDynamicMeshChangeTracker ChangeTracker(&Mesh);
		ChangeTracker.BeginChange();

		FDynamicMeshEditor AppendEditor(&NewMesh);
		FMeshIndexMappings IndexMaps; FDynamicMeshEditResult EditResult;
		AppendEditor.AppendTriangles(&Mesh, TrisToSeparate, IndexMaps, EditResult);

		FDynamicMeshEditor DeleteEditor(&Mesh);
		DeleteEditor.RemoveTriangles(TrisToSeparate, true, [&ChangeTracker](int TriangleID) { ChangeTracker.SaveTriangle(TriangleID, true); });

		// how to compact as a change?
		EditChange = MakeUnique<FMeshChange>(ChangeTracker.EndChange());
	});

	GS::AddChange(MeshSO, MoveTemp(EditChange), LOCTEXT("SeparateTriangles", "Separate Triangles"), true);

	UGSSceneSubsystem::Get()->CreateNewMeshSceneObject([&](UDynamicMeshSO& NewSO) {
		NewSO.Initialize(UGSSceneSubsystem::Get()->TargetWorld, MoveTemp(NewMesh));
		FString NewName = MeshSO->GetObjectName().GetBaseName() + TEXT("_part");
		NewSO.EditName([&](FGSObjectName& Name) {
			Name.BaseName = NewName;
		});
		NewSO.SetTransform( MeshSO->GetTransform() );
	});

	GS::EndChanges();

	return true;
}


bool GS::NewPolygroupsForSelection(UDynamicMeshSO* MeshSO, int SetExplicitID, bool bClearSelection)
{
	if (MeshSO->HasCurrentElementSelection() == false)
		return false;

	TArray<int> TriangleROI;
	MeshSO->GetSelectedTriangles(TriangleROI);

	FText ChangeText = (SetExplicitID == 0) ? LOCTEXT("ClearGroups", "Clear Groups")
		: ((SetExplicitID < 0) ? LOCTEXT("NewGroup", "New Group") : LOCTEXT("SetGroup", "Set Group"));
	GS::BeginChanges(ChangeText);

	FDynamicMesh3 NewMesh;
	TUniquePtr<FMeshChange> EditChange;
	MeshSO->EditMesh([&](FDynamicMesh3& Mesh) {

		FMeshConnectedComponents Components(&Mesh);
		Components.FindConnectedTriangles(TriangleROI);

		FDynamicMeshChangeTracker ChangeTracker(&Mesh);
		ChangeTracker.BeginChange();

		for (FMeshConnectedComponents::FComponent& Component : Components)
		{
			int new_gid = (SetExplicitID >= 0) ? SetExplicitID : Mesh.AllocateTriangleGroup();
			for (int tid : Component.Indices) {
				ChangeTracker.SaveTriangle(tid, false);
				Mesh.SetTriangleGroup(tid, new_gid);
			}
		}

		EditChange = MakeUnique<FMeshChange>(ChangeTracker.EndChange());
	});

	GS::AddChange(MeshSO, MoveTemp(EditChange), ChangeText, true);

	if (bClearSelection)
		MeshSO->ClearCurrentElementSelection();

	GS::EndChanges();
	return true;
}



void GS::ClearSelection(UDynamicMeshSO* MeshSO)
{
	if (MeshSO->HasCurrentElementSelection() == false)
		return;

	GS::BeginChanges(LOCTEXT("ClearSelection", "Clear Selection"));
	TUniquePtr<FToolCommandChange> ClearChange = MeshSO->ClearCurrentElementSelection();
	GS::AddChange(MeshSO, MoveTemp(ClearChange), LOCTEXT("ClearSelection", "Clear Selection"), false);
	GS::EndChanges();
}

void GS::SelectAll(UDynamicMeshSO* MeshSO)
{
	TArray<int> AddTris;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		for (int tid : Mesh.TriangleIndicesItr()) {
			if (MeshSO->IsSelected(tid) == false)
				AddTris.Add(tid);
		}
	});
	if (AddTris.Num() == 0)
		return;

	GS::BeginChanges(LOCTEXT("SelectAll", "Select All"));
	MeshSO->BeginElementSelectionChange();
	MeshSO->UpdateElementSelection(AddTris, false);
	TUniquePtr<FDynamicMeshSOSelectionChange> SelectionChange = MeshSO->EndElementSelectionChange();
	GS::AddChange(MeshSO, MoveTemp(SelectionChange), LOCTEXT("SelectAll", "Select All"), false);
	GS::EndChanges();
}

void GS::InvertSelection(UDynamicMeshSO* MeshSO)
{
	if (MeshSO->HasCurrentElementSelection() == false)		// don't invert if no selection
		return;

	TArray<int> AddTris;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		for (int tid : Mesh.TriangleIndicesItr()) {
			if (MeshSO->IsSelected(tid) == false)
				AddTris.Add(tid);
		}
	});
	if (AddTris.Num() == 0) {
		GS::ClearSelection(MeshSO);
		return;
	}

	GS::BeginChanges(LOCTEXT("InvertSelection", "Invert Selection"));
	TUniquePtr<FToolCommandChange> ClearChange = MeshSO->ClearCurrentElementSelection();
	if (ClearChange.IsValid())
		GS::AddChange(MeshSO, MoveTemp(ClearChange), LOCTEXT("ClearSelection", "Clear Selection"), false);
	MeshSO->BeginElementSelectionChange();
	MeshSO->UpdateElementSelection(AddTris, false);
	TUniquePtr<FDynamicMeshSOSelectionChange> SelectionChange = MeshSO->EndElementSelectionChange();
	GS::AddChange(MeshSO, MoveTemp(SelectionChange), LOCTEXT("InvertSelection", "Invert Selection"), false);
	GS::EndChanges();
}



void GS::ExpandOrInvertConnected(UDynamicMeshSO* MeshSO, bool bInvert)
{
	if ( MeshSO->HasCurrentElementSelection() == false )
		return;	

	TArray<int> CurTris;
	TSet<int> ConnectedTris;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		for (int tid : Mesh.TriangleIndicesItr()) {
			if (MeshSO->IsSelected(tid))
				CurTris.Add(tid);
		}
		FMeshConnectedComponents::GrowToConnectedTriangles(&Mesh, CurTris, ConnectedTris);
	});

	for ( int tid : CurTris )
		ConnectedTris.Remove(tid);

	FText Message = (bInvert) ? LOCTEXT("InvertConnected", "Invert (Connected)") : LOCTEXT("ExpandConnected", "Expand (Connected)");

	GS::BeginChanges(Message);
	MeshSO->BeginElementSelectionChange();
	if (bInvert)
		MeshSO->UpdateElementSelection(CurTris, true);
	MeshSO->UpdateElementSelection(ConnectedTris, false);
	TUniquePtr<FDynamicMeshSOSelectionChange> SelectionChange = MeshSO->EndElementSelectionChange();
	GS::AddChange(MeshSO, MoveTemp(SelectionChange), Message, false);
	GS::EndChanges();
}


void GS::ExpandToGroups(UDynamicMeshSO* MeshSO, int FromSingleSeedTri, bool bSuppressChange)
{
	if (MeshSO->HasCurrentElementSelection() == false)
		return;

	TArray<int> CurTris;
	TArray<int> CurGroups;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		for (int tid : Mesh.TriangleIndicesItr()) {
			if (MeshSO->IsSelected(tid)) {
				CurTris.Add(tid);
				CurGroups.Add(Mesh.GetTriangleGroup(tid));
			}
		}
	});

	TArray<int>* UseSeedTris = &CurTris;
	TArray<int> TmpTris;
	if (FromSingleSeedTri >= 0) {
		TmpTris.Add(FromSingleSeedTri);
		UseSeedTris = &TmpTris;
		CurGroups.Reset();
		MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
			CurGroups.Add(Mesh.GetTriangleGroup(FromSingleSeedTri));
		});
	}

	TSet<int> ConnectedTris;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		FMeshConnectedComponents::GrowToConnectedTriangles(&Mesh, *UseSeedTris, ConnectedTris, nullptr,
			[&](int fromtid, int nbrtid) { return CurGroups.Contains(Mesh.GetTriangleGroup(nbrtid)); });
	});

	for (int tid : CurTris)
		ConnectedTris.Remove(tid);
	if (ConnectedTris.Num() == 0)
		return;

	FText Message = LOCTEXT("ExpandToGroups", "Expand To Groups");

	if (!bSuppressChange) {
		GS::BeginChanges(Message);
		MeshSO->BeginElementSelectionChange();
		MeshSO->UpdateElementSelection(ConnectedTris, false);
		TUniquePtr<FDynamicMeshSOSelectionChange> SelectionChange = MeshSO->EndElementSelectionChange();
		GS::AddChange(MeshSO, MoveTemp(SelectionChange), Message, false);
		GS::EndChanges();
	}
	else {
		MeshSO->UpdateElementSelection(ConnectedTris, false);
	}
}


bool GS::TryExpandToBoundaryLoopRing(UDynamicMeshSO* MeshSO, int SeedTri, bool bSuppressChange)
{
	TSet<int> RingTris;
	bool bIsBorderTri = false;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		if (Mesh.IsTriangle(SeedTri) == false)
			return;

		FMeshBoundaryLoops Loops(&Mesh, true);
		if (Loops.GetLoopCount() == 0)
			return;

		// find the boundary loop(s) that the seed triangle is connected to, via any
		// of its vertices that lie on an open boundary
		FIndex3i TriV = Mesh.GetTriangle(SeedTri);
		TSet<int> LoopIndices;
		for (int j = 0; j < 3; ++j) {
			int LoopIdx = Loops.FindLoopContainingVertex(TriV[j]);
			if (LoopIdx >= 0)
				LoopIndices.Add(LoopIdx);
		}
		if (LoopIndices.Num() == 0)
			return;

		bIsBorderTri = true;

		// select every triangle in the one-ring of every vertex along the matched loop(s)
		for (int LoopIdx : LoopIndices) {
			for (int vid : Loops[LoopIdx].Vertices) {
				Mesh.EnumerateVertexTriangles(vid, [&](int32 tid) { RingTris.Add(tid); });
			}
		}
	});

	if (bIsBorderTri == false)
		return false;

	FText Message = LOCTEXT("SelectBoundaryRing", "Select Boundary Ring");
	if (!bSuppressChange) {
		GS::BeginChanges(Message);
		MeshSO->BeginElementSelectionChange();
		MeshSO->UpdateElementSelection(RingTris, false);
		TUniquePtr<FDynamicMeshSOSelectionChange> SelectionChange = MeshSO->EndElementSelectionChange();
		GS::AddChange(MeshSO, MoveTemp(SelectionChange), Message, false);
		GS::EndChanges();
	}
	else {
		MeshSO->UpdateElementSelection(RingTris, false);
	}
	return true;
}


void GS::SelectLargest(UDynamicMeshSO* MeshSO, bool bByArea)
{
	TArray<int> CurSelection;
	MeshSO->GetSelectedTriangles(CurSelection);
	
	TArray<int> NewSelection;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		FMeshConnectedComponents Components(&Mesh);
		Components.FindConnectedTriangles();
		int UseComponent = -1;
		if (Components.Num() == 1) {
			UseComponent = 0;
		} else {
			if (!bByArea) {
				UseComponent = Components.GetLargestIndexByCount();
			}
			else {
				TArray<FVector2d> Areas;  Areas.Reserve(Components.Num());
				for (int i = 0; i < Components.Num(); ++i) {
					double Area = TMeshQueries<FDynamicMesh3>::GetVolumeArea(Mesh, Components[i].Indices).Y;
					Areas.Add( FVector2d(i, Area) );
				}
				Areas.Sort([](const FVector2d& A, const FVector2d& B) { return A.Y > B.Y; });
				UseComponent = (int)Areas[0].X;
			}
		}

		NewSelection = MoveTemp(Components[UseComponent].Indices);
	});

	// ignore if same tris
	CurSelection.Sort();
	NewSelection.Sort();
	if (CurSelection.Num() == NewSelection.Num()) {
		if (CurSelection == NewSelection)
			return;
	}

	FText Message = LOCTEXT("Largest", "Select Largest");
	GS::BeginChanges(Message);
	MeshSO->BeginElementSelectionChange();
	MeshSO->UpdateElementSelection(CurSelection, true);
	MeshSO->UpdateElementSelection(NewSelection, false);
	TUniquePtr<FDynamicMeshSOSelectionChange> SelectionChange = MeshSO->EndElementSelectionChange();
	GS::AddChange(MeshSO, MoveTemp(SelectionChange), Message, false);
	GS::EndChanges();
}



void GS::GrowShrinkSelection(UDynamicMeshSO* MeshSO, bool bGrow)
{
	if (MeshSO->HasCurrentElementSelection() == false)
		return;

	TSet<int> CurTris;
	TArray<int> ModifiedTris;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		FMeshFaceSelection Selection(&Mesh);
		for (int tid : Mesh.TriangleIndicesItr()) {
			if (MeshSO->IsSelected(tid)) {
				CurTris.Add(tid);
				Selection.Select(tid);
			}
		}

		if (bGrow)
			Selection.ExpandToOneRingNeighbours();
		else
			Selection.ContractBorderByOneRingNeighbours(1, true);

		if (bGrow) {
			for (int tid : Selection) {
				if (CurTris.Contains(tid) == false)
					ModifiedTris.Add(tid);
			}
		} else {
			for (int tid : CurTris) {
				if (Selection.IsSelected(tid) == false)
					ModifiedTris.Add(tid);
			}
		}
	});

	FText Message = (bGrow) ? LOCTEXT("GrowSelection", "Grow Selection") : LOCTEXT("ShrinkSelection", "Shrink Selection");

	GS::BeginChanges(Message);
	MeshSO->BeginElementSelectionChange();
	if (bGrow)
		MeshSO->UpdateElementSelection(ModifiedTris, false);
	else
		MeshSO->UpdateElementSelection(ModifiedTris, true);
	TUniquePtr<FDynamicMeshSOSelectionChange> SelectionChange = MeshSO->EndElementSelectionChange();
	GS::AddChange(MeshSO, MoveTemp(SelectionChange), Message, false);
	GS::EndChanges();
}



void GS::OptimizeSelection(UDynamicMeshSO* MeshSO, bool bSuppressChange)
{
	if (MeshSO->HasCurrentElementSelection() == false)
		return;

	TArray<int32> Added;
	TArray<int32> Removed;
	MeshSO->ProcessMesh([&](const FDynamicMesh3& Mesh) {
		FMeshFaceSelection FaceSelection(&Mesh);
		MeshSO->ProcessSelection([&](const FGeometrySelection& Selection) {
			EnumerateSelectionTriangles(Selection, Mesh, [&](int32 tid) {
				FaceSelection.Select(tid);
			});
			bool bModified = FaceSelection.LocalOptimize(true);
			if (bModified) {
				EnumerateSelectionTriangles(Selection, Mesh, [&](int32 tid) {
					if ( FaceSelection.IsSelected(tid) == false )
						Removed.Add(tid);
				});
				for ( int tid : FaceSelection ) {
					if ( MeshSO->IsSelected(tid) == false )
						Added.Add(tid);
				}
			}
		});
	});
	if (Removed.Num() == 0 && Added.Num() == 0)
		return;

	if (bSuppressChange) {
		// Caller owns the undo record (typically because it's bundling this with other
		// selection edits) — just mutate the SO's element selection and skip the
		// BeginChanges/AddChange/EndChanges wrapper.
		MeshSO->UpdateElementSelection(Removed, true);
		MeshSO->UpdateElementSelection(Added, false);
		return;
	}

	GS::BeginChanges(LOCTEXT("OptimizeSelection", "Optimize Selection"));
	MeshSO->BeginElementSelectionChange();
	MeshSO->UpdateElementSelection(Removed, true);
	MeshSO->UpdateElementSelection(Added, false);
	TUniquePtr<FDynamicMeshSOSelectionChange> SelectionChange = MeshSO->EndElementSelectionChange();
	GS::AddChange(MeshSO, MoveTemp(SelectionChange), LOCTEXT("OptimizeSelection", "Optimize Selection"), false);
	GS::EndChanges();
}


void GS::ApplySelectionEdit(UDynamicMeshSO* MeshSO, const TSet<int>& NewSelection, GS::EMeshSelectionEditMode EditMode, const FText& Description)
{
	// we could compute minimal added and removed here, the same way OptimizeSelection does...

	GS::BeginChanges(Description);
	MeshSO->BeginElementSelectionChange();
	if (EditMode == GS::EMeshSelectionEditMode::Replace)
		MeshSO->ClearCurrentElementSelection();
	MeshSO->UpdateElementSelection(NewSelection, (EditMode == GS::EMeshSelectionEditMode::Remove));
	TUniquePtr<FDynamicMeshSOSelectionChange> SelectionChange = MeshSO->EndElementSelectionChange();
	GS::AddChange(MeshSO, MoveTemp(SelectionChange), Description, false);
	GS::EndChanges();
}


#undef LOCTEXT_NAMESPACE