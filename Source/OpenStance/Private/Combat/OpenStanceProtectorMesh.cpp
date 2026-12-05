#include "Combat/OpenStanceProtectorProfiles.h"

#include "Misc/ScopeLock.h"
#include "Math/StaticSpatialIndex.h"

// The protector's collision mesh queries (FOpenStanceProtectorProfile::RadiusAt, DistanceTo). The animation asks them on
// worker threads, many times a frame: each mesh gets a lookup of its triangles by height, built once and then only read.

namespace
{
	struct FProtectorSlabs
	{
		static constexpr int32 Count = 32;
		static constexpr int32 Sectors = 16;
		float Bottom = 0.0f;
		float Step = 1.0f;
		TArray<int32> Tris[Count];
		TArray<int32> RayTris[Count][Sectors];
		/** Each collision triangle's bounds, to pass over the ones out of reach before the exact test. */
		TArray<FBox> Bounds;
		using FSpatialProfile = FStaticSpatialIndex::FSpatialIndexProfile3D;
		TStaticSpatialIndexRTree<int32, FStaticSpatialIndex::TNodeSorterMorton<FSpatialProfile, 2>, FSpatialProfile> Surface;

		int32 SlabOf(float U) const
		{
			return FMath::Clamp(FMath::FloorToInt32((U - Bottom) / Step), 0, Count - 1);
		}
	};

	FVector Vertex(const FOpenStanceProtectorProfile& P, int32 Index)
	{
		const float* V = P.CollisionVerts[Index];
		return FVector(V[0], V[1], V[2]);
	}

	const FProtectorSlabs& SlabsFor(const FOpenStanceProtectorProfile& Profile)
	{
		static FCriticalSection Lock;
		static TMap<const FOpenStanceProtectorProfile*, TUniquePtr<FProtectorSlabs>> Built;
		// Profiles and their published lookups live for the lifetime of the module. One
		// arm solve asks about the same profile thousands of times on the same worker.
		static thread_local const FOpenStanceProtectorProfile* LastProfile = nullptr;
		static thread_local const FProtectorSlabs* LastSlabs = nullptr;
		if (LastProfile == &Profile)
		{
			return *LastSlabs;
		}
		FScopeLock Guard(&Lock);
		if (const TUniquePtr<FProtectorSlabs>* Found = Built.Find(&Profile))
		{
			LastProfile = &Profile;
			LastSlabs = Found->Get();
			return *LastSlabs;
		}
		TUniquePtr<FProtectorSlabs> Slabs = MakeUnique<FProtectorSlabs>();
		float Low = TNumericLimits<float>::Max(), High = TNumericLimits<float>::Lowest();
		for (int32 Index = 0; Index < Profile.NumCollisionVerts; ++Index)
		{
			Low = FMath::Min(Low, Profile.CollisionVerts[Index][2]);
			High = FMath::Max(High, Profile.CollisionVerts[Index][2]);
		}
		Slabs->Bottom = Low;
		Slabs->Step = FMath::Max((High - Low) / FProtectorSlabs::Count, 0.01f);
		for (int32 Tri = 0; Tri < Profile.NumCollisionTris; ++Tri)
		{
			FBox& Box = Slabs->Bounds.Add_GetRef(FBox(ForceInit));
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				Box += Vertex(Profile, Profile.CollisionTris[Tri][Corner]);
			}
			const int32 First = Slabs->SlabOf(Box.Min.Z), Last = Slabs->SlabOf(Box.Max.Z);
			for (int32 Slab = First; Slab <= Last; ++Slab)
			{
				Slabs->Tris[Slab].Add(Tri);
			}
			for (int32 Sector = 0; Sector < FProtectorSlabs::Sectors; ++Sector)
			{
				const double Width = 2.0 * UE_DOUBLE_PI / FProtectorSlabs::Sectors;
				const FVector2D Start(FMath::Cos(Sector * Width), FMath::Sin(Sector * Width));
				const FVector2D End(FMath::Cos((Sector + 1) * Width), FMath::Sin((Sector + 1) * Width));
				bool bAfterStart = false, bBeforeEnd = false;
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const FVector2D XY(Vertex(Profile, Profile.CollisionTris[Tri][Corner]));
					bAfterStart |= FVector2D::CrossProduct(Start, XY) >= -UE_KINDA_SMALL_NUMBER;
					bBeforeEnd |= FVector2D::CrossProduct(XY, End) >= -UE_KINDA_SMALL_NUMBER;
				}
				// Exclude only triangles wholly outside either half-plane of the wedge.
				if (bAfterStart && bBeforeEnd)
				{
					for (int32 Slab = First; Slab <= Last; ++Slab)
					{
						Slabs->RayTris[Slab][Sector].Add(Tri);
					}
				}
			}
		}
		TArray<TPair<FBox, int32>> Elements;
		Elements.Reserve(Slabs->Bounds.Num());
		for (int32 Tri = 0; Tri < Slabs->Bounds.Num(); ++Tri)
		{
			Elements.Emplace(Slabs->Bounds[Tri], Tri);
		}
		Slabs->Surface.Init(MoveTemp(Elements));
		LastProfile = &Profile;
		LastSlabs = Slabs.Get();
		Built.Add(&Profile, MoveTemp(Slabs));
		return *LastSlabs;
	}
}

float FOpenStanceProtectorProfile::RadiusAt(float U, float Angle) const
{
	if (!HasCollision())
	{
		// The Rows table: the shell's radius by height band and direction, measured before the collision mesh existed.
		if (U < Rows[0][0] || U > Rows[Slices - 1][0])
		{
			return 0.0f;
		}
		int32 Lower = 0;
		while (Lower < Slices - 2 && U > Rows[Lower + 1][0])
		{
			++Lower;
		}
		const float* A = Rows[Lower];
		const float* B = Rows[Lower + 1];
		const float T = FMath::Clamp((U - A[0]) / FMath::Max(B[0] - A[0], 0.01f), 0.0f, 1.0f);
		const float Bin = FMath::Fmod(Angle / (2.0f * PI) * Bins + Bins, static_cast<float>(Bins));
		const int32 I0 = FMath::Clamp(FMath::FloorToInt32(Bin), 0, Bins - 1);
		const int32 I1 = (I0 + 1) % Bins;
		const float W = Bin - I0;
		if (A[1 + I0] <= 0.0f || A[1 + I1] <= 0.0f || B[1 + I0] <= 0.0f || B[1 + I1] <= 0.0f)
		{
			return 0.0f;   // an opening: the armhole, the back, a hem that is front only
		}
		return FMath::Lerp(FMath::Lerp(A[1 + I0], A[1 + I1], W), FMath::Lerp(B[1 + I0], B[1 + I1], W), T);
	}

	const FProtectorSlabs& Slabs = SlabsFor(*this);
	if (U < Slabs.Bottom || U > Slabs.Bottom + Slabs.Step * FProtectorSlabs::Count)
	{
		return 0.0f;
	}
	// A ray out from the spine axis at this height; the shell's outer surface is the farthest triangle it crosses.
	const FVector Origin(0.0, 0.0, U);
	const FVector Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
	float Farthest = 0.0f;
	const double RayAngle = FMath::Atan2(Direction.Y, Direction.X);
	const double PositiveAngle = RayAngle < 0.0 ? RayAngle + 2.0 * UE_DOUBLE_PI : RayAngle;
	const int32 Sector = FMath::Clamp(static_cast<int32>(PositiveAngle * FProtectorSlabs::Sectors / (2.0 * UE_DOUBLE_PI)), 0, FProtectorSlabs::Sectors - 1);
	for (const int32 Tri : Slabs.RayTris[Slabs.SlabOf(U)][Sector])
	{
		const FVector A = Vertex(*this, CollisionTris[Tri][0]);
		const FVector B = Vertex(*this, CollisionTris[Tri][1]);
		const FVector C = Vertex(*this, CollisionTris[Tri][2]);
		const FVector E1 = B - A, E2 = C - A;
		const FVector P = FVector::CrossProduct(Direction, E2);
		const double Det = E1 | P;
		if (FMath::Abs(Det) < 1e-9)
		{
			continue;
		}
		const double Inv = 1.0 / Det;
		const FVector S = Origin - A;
		const double Bu = (S | P) * Inv;
		if (Bu < 0.0 || Bu > 1.0)
		{
			continue;
		}
		const FVector Q = FVector::CrossProduct(S, E1);
		const double Bv = (Direction | Q) * Inv;
		if (Bv < 0.0 || Bu + Bv > 1.0)
		{
			continue;
		}
		const double T = (E2 | Q) * Inv;
		if (T > 0.0)
		{
			Farthest = FMath::Max(Farthest, static_cast<float>(T));
		}
	}
	return Farthest;
}

float FOpenStanceProtectorProfile::DistanceTo(const FVector& Local) const
{
	if (!HasCollision())
	{
		return 1.0e6f;
	}
	const FProtectorSlabs& Slabs = SlabsFor(*this);
	// Only triangles within reach in height can be nearest when they are near at all: look as far as 60 cm up and down.
	constexpr float Reach = 60.0f;
	const int32 First = Slabs.SlabOf(static_cast<float>(Local.Z) - Reach);
	const int32 Last = Slabs.SlabOf(static_cast<float>(Local.Z) + Reach);
	if (Local.Z + Reach < Slabs.Bottom || Local.Z - Reach > Slabs.Bottom + Slabs.Step * FProtectorSlabs::Count)
	{
		return 1.0e6f;
	}
	double Best = TNumericLimits<double>::Max();
	for (int32 Slab = First; Slab <= Last; ++Slab)
	{
		for (const int32 Tri : Slabs.Tris[Slab])
		{
			if (Slabs.Bounds[Tri].ComputeSquaredDistanceToPoint(Local) > Best)
			{
				continue;
			}
			const FVector Closest = FMath::ClosestPointOnTriangleToPoint(Local, Vertex(*this, CollisionTris[Tri][0]),
				Vertex(*this, CollisionTris[Tri][1]), Vertex(*this, CollisionTris[Tri][2]));
			Best = FMath::Min(Best, FVector::DistSquared(Closest, Local));
		}
	}
	return Best == TNumericLimits<double>::Max() ? 1.0e6f : static_cast<float>(FMath::Sqrt(Best));
}

bool FOpenStanceProtectorProfile::NearestOnSurface(const FVector& Local, FVector& OutPoint, float MaxDistance) const
{
	if (!HasCollision())
	{
		return false;
	}
	const FProtectorSlabs& Slabs = SlabsFor(*this);
	const float Reach = FMath::Max(MaxDistance, 0.0f);
	if (Local.Z + Reach < Slabs.Bottom || Local.Z - Reach > Slabs.Bottom + Slabs.Step * FProtectorSlabs::Count)
	{
		return false;
	}
	double Best = static_cast<double>(Reach) * Reach;
	bool bFound = false;
	Slabs.Surface.ForEachIntersectingElement(FStaticSpatialIndex::FSphere(Local, Reach), [&](int32 Tri)
	{
		if (Slabs.Bounds[Tri].ComputeSquaredDistanceToPoint(Local) > Best)
		{
			return;
		}
		const FVector Closest = FMath::ClosestPointOnTriangleToPoint(Local, Vertex(*this, CollisionTris[Tri][0]),
			Vertex(*this, CollisionTris[Tri][1]), Vertex(*this, CollisionTris[Tri][2]));
		const double D = FVector::DistSquared(Closest, Local);
		if (D < Best || (!bFound && D == Best))
		{
			Best = D;
			OutPoint = Closest;
			bFound = true;
		}
	});
	return bFound;
}
