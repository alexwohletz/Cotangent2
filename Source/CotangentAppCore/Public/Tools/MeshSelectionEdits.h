#pragma once

#include "MeshScene/DynamicMeshSO.h"

namespace GS
{
	enum class EMeshSelectionEditMode
	{
		Add,
		Remove,
		Replace
	};


	COTANGENTAPPCORE_API
	bool DeleteSelectedTriangles(UDynamicMeshSO* MeshSO);

	COTANGENTAPPCORE_API
	bool DisconnectSelectedTriangles(UDynamicMeshSO* MeshSO);

	COTANGENTAPPCORE_API
	bool SeparateSelectedTriangles(UDynamicMeshSO* MeshSO);

	COTANGENTAPPCORE_API
	bool NewPolygroupsForSelection(UDynamicMeshSO* MeshSO, int SetExplicitID = -1, bool bClearSelection = false);

	COTANGENTAPPCORE_API
	void ClearSelection(UDynamicMeshSO* MeshSO);

	COTANGENTAPPCORE_API
	void SelectAll(UDynamicMeshSO* MeshSO);

	COTANGENTAPPCORE_API
	void InvertSelection(UDynamicMeshSO* MeshSO);

	COTANGENTAPPCORE_API
	void ExpandOrInvertConnected(UDynamicMeshSO* MeshSO, bool bInvert);

	COTANGENTAPPCORE_API
	void ExpandToGroups(UDynamicMeshSO* MeshSO, int FromSingleSeedTri = -1, bool bSuppressChange = false);

	/**
	 * If SeedTri touches an open mesh boundary loop, select all triangle one-rings
	 * connected to every vertex of that boundary loop.
	 * @return true if SeedTri was a border triangle and the ring selection was applied,
	 *         false if SeedTri does not touch any open boundary (caller may fall back).
	 */
	COTANGENTAPPCORE_API
	bool TryExpandToBoundaryLoopRing(UDynamicMeshSO* MeshSO, int SeedTri, bool bSuppressChange = false);

	COTANGENTAPPCORE_API
	void SelectLargest(UDynamicMeshSO* MeshSO, bool bByArea);

	COTANGENTAPPCORE_API
	void GrowShrinkSelection(UDynamicMeshSO* MeshSO, bool bGrow);

	COTANGENTAPPCORE_API
	void OptimizeSelection(UDynamicMeshSO* MeshSO, bool bSuppressChange = false);

	COTANGENTAPPCORE_API
	void ApplySelectionEdit(UDynamicMeshSO* MeshSO, const TSet<int>& NewSelection, EMeshSelectionEditMode EditMode, const FText& Description);

}