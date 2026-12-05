#pragma once

#include "CoreMinimal.h"

/**
 * One match build's chest protector, measured at rest by Tools/Blender/measure_protector_profile.py, for the arms'
 * contact with it (UOpenStanceFighterAnimInstance). The torso frame comes from bone positions only:
 *   - origin: spine_04
 *   - Up: from spine_03 to spine_05
 *   - Lateral: from clavicle_l to clavicle_r, square to Up
 *   - Forward: square to both, the way the fighter faces
 * The padded shell is cut into Slices bands along Up. Each band holds its height (cm from spine_04) and the shell's outer
 * radius from the spine axis in Bins directions, counter-clockwise from Lateral towards Forward (cm). 0 means no shell in
 * that direction: the back opening, the armholes, or a hem that is front only.
 */
struct FOpenStanceProtectorProfile
{
	static constexpr int32 Slices = 9;
	static constexpr int32 Bins = 24;

	const TCHAR* Build;          // <Kind>_<Sex>, e.g. Tall_Male
	float UpperSleeveCm;         // the jacket sleeve's mean radius plus clearance for its folds
	float LowerSleeveCm;         // and around the forearm
	float Rows[Slices][1 + Bins];
	/**
	 * Each upper arm's direction (left, right) in the torso frame (Lateral, Forward, Up) at the pose the jacket's shoulder
	 * correctives were made for (Tools/Blender/add_jacket_shoulder_correctives.py); zero when the build has none.
	 */
	float ShoulderFoldRef[2][3];

	/** The build standing at rest, floor to the top of the head (cm). */
	float HeightCm;

	/**
	 * Where the torso frame sits in each captured guard (Tools/Unreal/measure_guard_torso.py), indexed by EOpenStanceGuard,
	 * for hit registration (FOpenStanceHitRegistry::PlaceProtector). Each is in the fighter's own frame (Forward, Right,
	 * Up; Forward towards the opponent) for a right-lead stance: Origin in cm from the floor point under the fighter, then
	 * the frame's Up, Lateral and Forward directions. Zero when the build was not measured.
	 */
	struct FGuardTorso
	{
		float Origin[3];
		float Up[3];
		float Lateral[3];
		float Forward[3];
	};
	FGuardTorso Guards[4];

	/**
	 * The protector's collision mesh: its padded shell, reduced, in the torso frame (cm: Lateral, Forward, Up from
	 * spine_04). Gloves and foot guards score on it (FOpenStanceHitRegistry::TouchesProtector) and the arms rest on it.
	 * Null when the build has none (the Rows table stands in).
	 */
	const float (*CollisionVerts)[3];
	int32 NumCollisionVerts;
	const int32 (*CollisionTris)[3];
	int32 NumCollisionTris;

	/**
	 * The shell's outer radius at height U (cm along Up) in direction Angle (radians from Lateral towards Forward); 0
	 * where there is none (the back opening, the armholes, above and below it). From the collision mesh: the farthest
	 * point where a ray out from the spine axis at that height meets it. Without one, from the Rows table.
	 */
	float RadiusAt(float U, float Angle) const;

	/** The shortest distance (cm) from a point in the torso frame to the collision mesh's surface; a large value without one. */
	float DistanceTo(const FVector& Local) const;

	/** The nearest point on the collision mesh's surface to a point in the torso frame; false without one, or with none
	 *  within MaxDistance cm (the arm contact asks only for what a sleeve's radius could touch: searching the whole shell
	 *  for every sample made the per-frame arm search cost seconds a frame). */
	bool NearestOnSurface(const FVector& Local, FVector& OutPoint, float MaxDistance = 60.0f) const;

	/** Whether the collision mesh is there (a profile measured before it existed has only the Rows table). */
	bool HasCollision() const { return CollisionVerts && CollisionTris && NumCollisionTris > 0; }
};

namespace OpenStanceProtectorProfiles
{
	/** The profile for a build key (<Kind>_<Sex>), or null when that build has none. */
	OPENSTANCE_API const FOpenStanceProtectorProfile* Find(const FString& Build);
}
