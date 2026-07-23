#include "Util/MeshCutUtils.h"

#include "Selections/MeshConnectedComponents.h"
#include "PlaneTypes.h"

using namespace GS;
using namespace UE::Geometry;

void GS::FindPlaneCutSegmentsConnectedToTri(const FDynamicMesh3& Mesh,
	int ConnectedToTriID,
	FFrame3d CutFrame,
	TArray<FTriSegment>& SegmentsOut,
	bool bIncludePlanarTriangles,
	bool bReverseOrientation,
	TArray<int>* pTempBuffer,
	TSet<int>* pTempSet,
	double OnPlaneTolerance)
{
	if ( !ensure(Mesh.IsTriangle(ConnectedToTriID)) )
		return;

	FPlane3d CutPlane(CutFrame.Z(), CutFrame.Origin);
	auto ClampedPlaneDist = [](const FPlane3d& plane, const FVector3d& v, double OnPlaneTolerance) {
		double dist = plane.Normal.Dot(v) - plane.Constant;
		return (FMathd::Abs(dist) < OnPlaneTolerance) ? 0 : dist;
	};
	auto IsTriCrossing = [&](int tid) {
		FVector3d A, B, C;
		Mesh.GetTriVertices(tid, A, B, C);
		double a = ClampedPlaneDist(CutPlane, A, OnPlaneTolerance);
		double b = ClampedPlaneDist(CutPlane, B, OnPlaneTolerance);
		double c = ClampedPlaneDist(CutPlane, C, OnPlaneTolerance);
		return (a * b <= 0 || b * c <= 0 || c * a <= 0);
	};

	TArray<int> LocalTempBuffer;
	TArray<int>& TempBuffer1 = (pTempBuffer != nullptr) ? *pTempBuffer : LocalTempBuffer;
	TempBuffer1.Reset();
	TSet<int> LocalTempSet;
	TSet<int>& CutROI = (pTempSet != nullptr) ? *pTempSet : LocalTempSet;
	CutROI.Reset();

	// find initial 
	TArray<int> InitialROI;
	InitialROI.Add(ConnectedToTriID);	// argh GrowToConnectedTriangles should take TArrayView...
	FMeshConnectedComponents::GrowToConnectedTriangles(&Mesh, InitialROI, CutROI, &TempBuffer1,
		[&](int CurTriID, int NbrTriID) { 
			return IsTriCrossing(NbrTriID);
	});

	for (int tid : CutROI)
	{
		FVector3d Tri[3];
		Mesh.GetTriVertices(tid, Tri[0], Tri[1], Tri[2]);
		double Dist[3]; bool OnPlane[3]; int NumOnPlane = 0;
		for (int j = 0; j < 3; ++j) {
			Dist[j] = ClampedPlaneDist(CutPlane, Tri[j], OnPlaneTolerance);
			OnPlane[j] = (Dist[j] == 0);		// ClampedPlaneDist returns 0 within tolerance
			if (OnPlane[j]) {
				Dist[j] = 0;
				NumOnPlane++;
			}
		}
		bool Crossing[3]; int NumCrossings = 0;
		for (int j = 0; j < 3; ++j) {
			Crossing[j] = Dist[j] * Dist[(j+1)%3] < 0;
			if (Crossing[j]) NumCrossings++;
		}

		ensure(NumCrossings + NumOnPlane <= 3);

		// on-plane triangles either get fully added, or ignored
		if (NumCrossings + NumOnPlane >= 3) {
			if (bIncludePlanarTriangles) {
				for (int j = 0; j < 3; ++j)
					SegmentsOut.Add({ tid, Tri[j], Tri[(j+1)%3] });
			}
			continue;
		}
		if (NumCrossings + NumOnPlane == 1) {
			// this should only happen in cases where a single vertex is on the plane, which we can skip
			continue;
		}
		check(NumCrossings + NumOnPlane == 2);
			
		// indices of crossings and on-plane
		// prob could have built this above instead of Crossing/OnPlane
		int ci[2] = { -1,-1 }, pi[2] = { -1,-1 };		
		for (int j = 0; j < 3; ++j) {
			if (Crossing[j]) ci[(ci[0]==-1)?0:1] = j;
			if (OnPlane[j]) pi[(pi[0]==-1)?0:1] = j;
		}

		if (NumOnPlane == 2) 
		{
			// is this always right??
			int a = pi[0], b = pi[1];
			if (bReverseOrientation) Swap(a, b);
			SegmentsOut.Add({ tid, Tri[a], Tri[b] });
		}
		else 
		{
			int i0 = ci[0];
			int a0 = i0, b0 = (i0 + 1) % 3;
			double Param0 = Dist[a0] / (Dist[a0] - Dist[b0]);
			FVector3d Edge0 = Lerp(Tri[a0], Tri[b0], Param0);
			bool bPosToNeg = (Dist[a0] > Dist[b0]);
			//int dir0 =  ? 1 : 0;		// 1 = positive-to-negative crossing

			if (NumCrossings == 2) 
			{
				int i1 = ci[1];
				int a1 = i1, b1 = (i1 + 1) % 3;
				double Param1 = Dist[a1] / (Dist[a1] - Dist[b1]);
				FVector3d Edge1 = Lerp(Tri[a1], Tri[b1], Param1);

				bool bSwap = (bPosToNeg);
				if (bReverseOrientation) bSwap = !bSwap;
				if (bSwap)
					SegmentsOut.Add({ tid, Edge1, Edge0 });
				else
					SegmentsOut.Add({ tid, Edge0, Edge1 });
			} 
			else 
			{
				int b = pi[0];
				bool bSwap = (!bPosToNeg);
				if (bReverseOrientation) bSwap = !bSwap;
				if ( bSwap )
					SegmentsOut.Add({ tid, Edge0, Tri[b] });
				else
					SegmentsOut.Add({ tid, Tri[b], Edge0 });
			}
		}
	}

}