#include "Combat/OpenStanceProtectorProfiles.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceProtectorSurfaceTest, "OpenStance.Gear.ProtectorSurfaceQueries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceProtectorSurfaceTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Shape : { TEXT("Compact"), TEXT("LeanTall"), TEXT("Stocky"), TEXT("Tall") })
	{
		for (const TCHAR* Sex : { TEXT("Male"), TEXT("Female") })
		{
			const FString Build = FString::Printf(TEXT("%s_%s"), Shape, Sex);
			const FOpenStanceProtectorProfile* Profile = OpenStanceProtectorProfiles::Find(Build);
			if (!TestNotNull(Build, Profile) || !TestTrue(Build, Profile->HasCollision()))
			{
				return false;
			}
			const auto Vertex = [&](int32 Index)
			{
				const float* V = Profile->CollisionVerts[Index];
				return FVector(V[0], V[1], V[2]);
			};
			for (int32 I = 0; I < Profile->NumCollisionVerts; I += 43)
			{
				const FVector Surface = Vertex(I);
				FVector Found;
				TestTrue(Build + TEXT(" includes the reach boundary"), Profile->NearestOnSurface(Surface, Found, 0));
				const FVector Sample = Surface + FVector(2.3, -1.7, 4.1);
				double Best = TNumericLimits<double>::Max();
				for (int32 T = 0; T < Profile->NumCollisionTris; ++T)
				{
					const int32* Tri = Profile->CollisionTris[T];
					const FVector Point = FMath::ClosestPointOnTriangleToPoint(Sample, Vertex(Tri[0]), Vertex(Tri[1]), Vertex(Tri[2]));
					Best = FMath::Min(Best, FVector::Distance(Point, Sample));
				}
				TestFalse(Build + TEXT(" excludes out-of-reach triangles"), Profile->NearestOnSurface(Sample, Found, Best - 0.001));
				if (TestTrue(Build + TEXT(" finds triangle inside reach"), Profile->NearestOnSurface(Sample, Found, Best + 0.001)))
				{
					TestTrue(Build + TEXT(" returns exact nearest distance"), FMath::IsNearlyEqual(FVector::Distance(Found, Sample), Best, 1.e-6));
				}
			}
		}
	}
	return true;
}

#endif
