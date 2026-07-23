#include "Util/PlaneSegmentsUtils.h"

using namespace GS;
using namespace UE::Geometry;

double GS::SegmentWindingIntegral2d(TArrayView<FSegment2d> Segments, const FVector2d& QueryPoint)
{
	double Sum = 0;
	for (const FSegment2d& Seg : Segments)
	{
		FVector2d A = Seg.StartPoint() - QueryPoint, B = Seg.EndPoint() - QueryPoint;
		Sum += FMathd::Atan2(A.X * B.Y - A.Y * B.X, A.X * B.X + A.Y * B.Y);
	}
	return Sum / FMathd::TwoPi;
}


int GS::SegmentsWindingNumber(TArrayView<FSegment2d> Segments, const FVector2d& QueryPoint)
{
	int Winding = 0;

	int N = Segments.Num();
	if (N == 0) return 0;

	for (const FSegment2d& Seg : Segments) {
		FVector2d A = Seg.StartPoint(), B = Seg.EndPoint();

		if (A.Y <= QueryPoint.Y) { // y <= P.Y (below)

			if (B.Y > QueryPoint.Y)	{	// an upward crossing
				if (Orient(A, B, QueryPoint) > 0)  // P left of edge
					++Winding;	// have a valid up intersect
			}
		} else {    // y > P.Y  (above)
			if (B.Y <= QueryPoint.Y) {   // a downward crossing
				if (Orient(A, B, QueryPoint) < 0)  // P right of edge
					--Winding;						// have a valid down intersect
			}
		}
	}
	return Winding;
}




void GS::SegmentsToPolygons(TArrayView<FSegment2d> Segments, TArray<FPolygon2d>& PolygonsOut)
{
	// WARNING: this is not fully functional...

	TArray<FPolygon2d> Polygons;
	TArray<FSegment2d> Remaining;
	Remaining.Append(Segments);
	int TypeA = 0, TypeB = 0;
	while (Remaining.Num() > 0)
	{
		FPolygon2d Poly;
		FSegment2d Start = Remaining.Pop(EAllowShrinking::No);
		Poly.AppendVertex(Start.StartPoint());
		Poly.AppendVertex(Start.EndPoint());
		FVector2d First = Start.StartPoint();
		FVector2d Prev = Start.EndPoint();
		bool bClosedLoop = false;
		while (!bClosedLoop)
		{
			int N = Remaining.Num();
			for (int k = 0; k < N; ++k)
			{
				const FSegment2d& Cur = Remaining[k];
				if (FVector2d::DistSquared(Cur.StartPoint(), Prev) < FMathd::ZeroTolerance) {
					TypeA++;
					FVector2d Next = Cur.EndPoint();
					if (FVector2d::DistSquared(Next, First) < FMathd::ZeroTolerance) {
						bClosedLoop = true;
					}
					else {
						Poly.AppendVertex(Next);
						Prev = Next;
					}
					Remaining.RemoveAtSwap(k, EAllowShrinking::No);
					break;
				}
				else if (FVector2d::DistSquared(Cur.EndPoint(), Prev) < FMathd::ZeroTolerance) {
					TypeB++;
					FVector2d Next = Cur.StartPoint();
					if (FVector2d::DistSquared(Next, First) < FMathd::ZeroTolerance) {
						bClosedLoop = true;
					}
					else {
						Poly.AppendVertex(Next);
						Prev = Next;
					}
					Remaining.RemoveAtSwap(k, EAllowShrinking::No);
					break;
				}
			}
			if (Remaining.Num() == N) {
				// failed to make progress...we need to go back and try reverse direction!
				UE_LOG(LogTemp, Warning, TEXT("FORK"));
				break;
			}
		}
		Polygons.Add(MoveTemp(Poly));
	}
	//UE_LOG(LogTemp, Warning, TEXT("TypeA %d  TypeB %d"), TypeA, TypeB);
}
