#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "OpenStanceClothLibrary.generated.h"

class USkeletalMesh;
class USkeletalMeshComponent;
class UPhysicsAsset;

/** One Max Distance rule (see UOpenStanceClothLibrary::SetupSectionClothRules). */
USTRUCT(BlueprintType)
struct FOpenStanceClothRule
{
	GENERATED_BODY()

	/** Vertices at or above PinZ stay skinned. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float PinZ = 0.0f;

	/** Vertices at or below FreeZ may move MaxDistance cm (smoothstep in between). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float FreeZ = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float MaxDistance = 0.0f;

	/** The rule only applies inside this box (mesh space, cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	FVector BoxMin = FVector(-1.0e5);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	FVector BoxMax = FVector(1.0e5);

	/** The vertices this rule frees may swing out but never sink behind their skinned position (a backstop sphere). For
	 *  a garment over another layer of the same mesh, which the cloth cannot collide with; not for double-sided strips. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	bool bBackstop = false;

	/** A limit instead of an allowance: vertices in the box may move at most MaxDistance,
	 *  whatever the other rules give them. For a garment under another piece it may not collide with, such as the jacket
	 *  under the trunk protector (a thick closed shell, whose outer surface would push the jacket out through the foam). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	bool bLimit = false;

	/** When set, the rule applies by skin weight as well: in full to a vertex whose weight on bones whose names contain one
	 *  of these words reaches FullBoneWeight, fading out to none at no weight (no seam between the parts it covers and the
	 *  rest). With bLimit, e.g. the sleeves held near the arms they are skinned to. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	TArray<FString> BoneWords;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float FullBoneWeight = 0.5f;
};

/** How a garment's cloth behaves (see UOpenStanceClothLibrary::ConfigureClothFeel); stiffnesses are 0-1. */
USTRUCT(BlueprintType)
struct FOpenStanceClothFeel
{
	GENERATED_BODY()

	/** Stretch resistance along the mesh edges. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float EdgeStiffness = 1.0f;

	/** Bend resistance: low for cotton that folds, near 1 for a foam shell. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float BendingStiffness = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float AreaStiffness = 1.0f;

	/** Pull of each particle back toward where the animation puts it: 0 hangs free, near 1 springs back at once (foam). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float AnimDriveStiffness = 0.0f;

	/** Distance (cm) the cloth keeps from the mesh colliders under it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float CollisionThickness = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float Friction = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float Damping = 0.05f;

	/** Mass per area (kg/m^2): cotton twill ~0.35, a foam shell ~0.6. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float Density = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	bool bSelfCollisions = false;

	/** Solver iterations per substep (the mesh's shared config). The engine's 1 cannot settle the anim drive against the
	 *  mesh colliders: the cloth jittered into a frayed, crumpled surface and tore at the seams. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	int32 Iterations = 1;

	/** Substeps per frame (the mesh's shared config). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	int32 Subdivisions = 1;
};

/**
 * Editor scripting for cloth physics (Python: unreal.OpenStanceClothLibrary).
 *
 * Creates Chaos cloth on a skeletal mesh section and fills its Max Distance map from a height rule,
 * so garments can be set up from Tools/Unreal scripts instead of hand-painting in the mesh editor.
 * Coordinates are mesh space in centimetres (Z up, character standing at the origin).
 */
UCLASS()
class UOpenStanceClothLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Replace any cloth on SectionIndex (LOD 0) with a new clothing asset.
	 *
	 * Max Distance per simulation vertex = MaxDistance * smoothstep(PinZ -> FreeZ) on height, so
	 * vertices at or above PinZ stay skinned and vertices at or below FreeZ may move MaxDistance cm.
	 * Vertices outside the [BoxMin, BoxMax] box are pinned (use it to limit cloth to e.g. belt tails).
	 * PhysicsAsset provides the collision capsules (use the character's body physics asset).
	 * Returns a summary ("<verts> sim verts, <n> dynamic") or an error message starting with "ERROR".
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString SetupSectionCloth(USkeletalMesh* Mesh, int32 SectionIndex, UPhysicsAsset* PhysicsAsset,
		float PinZ, float FreeZ, float MaxDistance, FVector BoxMin, FVector BoxMax);

	/**
	 * Grow the capsule and sphere radii of every body whose bone name starts with one of BonePrefixes by Delta cm.
	 * Use it on a copy of the body physics asset for cloth collision: the body capsules sit inside the garments, so
	 * cloth colliding with them can slip behind the trouser surface. Returns "<bone> <old>-><new>" per shape.
	 */
	/**
	 * Like SetupSectionCloth with several rules: each simulation vertex takes the largest Max Distance any rule gives it,
	 * so one section (a merged mesh's jacket and trousers) can sway in one place and flap in another.
	 */
	/**
	 * KinematicBelowCm: a vertex the rules let move less than this many cm is kinematic (Max Distance 0): it follows its
	 * skinning exactly and costs no solving or collision. bSimulateProxy: simulate the section's LOD 1 proxy
	 * (BuildClothProxyLod) and skin the drawn section to it, mesh to mesh over several triangles (ProxyKernelCm): about a
	 * seventh of the particles; it bends a little differently from the drawn mesh's own skinning at the shoulders and elbows.
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString SetupSectionClothRules(USkeletalMesh* Mesh, int32 SectionIndex, UPhysicsAsset* PhysicsAsset,
		const TArray<FOpenStanceClothRule>& Rules, float KinematicBelowCm = 0.0f, bool bSimulateProxy = false);

	/** The LOD 0 section drawn with the material slot named SlotName, or -1. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static int32 FindSectionForMaterialSlot(USkeletalMesh* Mesh, FName SlotName);

	/** Bounds (mesh space, cm) of a LOD 0 section's vertices at rest. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FBox GetSectionBounds(USkeletalMesh* Mesh, int32 SectionIndex);

	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString InflateCapsules(UPhysicsAsset* PhysicsAsset, const TArray<FString>& BonePrefixes, float Delta);

	/**
	 * Live cloth state on a component: simulated assets, particle count, lowest particle (component space, cm) and the
	 * largest particle move since the previous call for the same component, e.g. "1 assets, 2275 particles, min z 74.1,
	 * max move 2.3 cm". "0 assets" means no simulation data exists. Call from the game thread of a playing world.
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString DescribeClothSimulation(USkeletalMeshComponent* Component);

	/**
	 * Create (or rebuild) the physics asset at AssetPath (e.g. "/Game/.../PA_Jacket_Collision") whose only bodies are skinned
	 * triangle mesh colliders made from the real triangles of each mesh in Sources (LOD 1, its simulation proxy, when it has one): the layers a garment's cloth must
	 * not go through (the bare body, the trousers under the jacket, the protector over it). The colliders are skinned by the
	 * cloth component's own bones, so every source must share the garment's skeleton, which the fighter pieces do (they all
	 * follow the body's pose). Sections whose material slot name contains one of SkipSlotWords are left out (eyebrow cards,
	 * hair). Set the result as the cloth's physics asset (SetupSectionClothRules). Needs p.ChaosCloth.UseLegacyEvolution=0.
	 * Sources also in InsideOnly keep only their inside faces (facing the body): for a closed piece with thickness worn over
	 * the garment (the trunk protector, the belt band). The collision is one-sided, so its outside faces would push the
	 * garment under it out through it; its inside faces push the garment back toward the body.
	 * With KeepMin below KeepMax only the triangles with a vertex in that box (mesh space at rest, cm) are kept: the part of
	 * each layer the simulated cloth can reach (the belt's tails, the collar). Every collider triangle is skinned each substep.
	 * Returns "<asset>: <mesh> <triangles> tris, ..." or "ERROR ...".
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString CreateMeshCollisionAsset(const FString& AssetPath, USkeletalMesh* PreviewMesh,
		const TArray<USkeletalMesh*>& Sources, const TArray<FString>& SkipSlotWords, const TArray<USkeletalMesh*>& InsideOnly,
		FVector KeepMin = FVector::ZeroVector, FVector KeepMax = FVector::ZeroVector);

	/**
	 * Create (or rebuild) the static mesh at AssetPath from the part of Source that rides Bone rigidly (vertices skinned to
	 * Bone by at least MinWeight; the trunk protector's shell on spine_04, not its straps), keeping only its outside faces
	 * (the side facing away from the body), in Bone's space: attached to that bone's socket it sits where the shell is drawn.
	 * Its collision is the triangles themselves (complex as simple), for the arms' physics bodies to be pushed off
	 * (UOpenStanceArmPush). Sections whose slot name contains one of SkipSlotWords are left out.
	 * With bConvexHull its collision is instead the convex hull of those faces (closed: nothing gets inside it, and a body
	 * in it is pushed straight out); the open shell had let a hand come up inside the protector from below and stay there.
	 * Returns "<asset>: <triangles> tris ..." or "ERROR ...".
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString CreateRigidCollisionMesh(const FString& AssetPath, USkeletalMesh* Source, FName Bone, float MinWeight,
		const TArray<FString>& SkipSlotWords, bool bConvexHull = false);

	/**
	 * Make PhysicsAsset the arms' bodies for UOpenStanceArmPush: bodies whose bone name starts with one of SimulatedPrefixes
	 * always simulate (whatever the component's own flag says, so a rebuilt physics state keeps them) without gravity and
	 * collide; every other body is kinematic without collision (the trunk and legs stay as the animation has them).
	 * Returns "<n> simulated, <m> kinematic".
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString PrepareArmBodies(UPhysicsAsset* PhysicsAsset, const TArray<FString>& SimulatedPrefixes);

	/** Apply Feel to every Chaos cloth config on Mesh (all its clothing assets). Returns a summary or "ERROR ...". */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString ConfigureClothFeel(USkeletalMesh* Mesh, const FOpenStanceClothFeel& Feel);

	/**
	 * Give Mesh a simulation proxy: LOD 1, LOD 0 reduced to about TargetVerts vertices (any LOD past 0 is replaced). While it
	 * exists, SetupSectionClothRules simulates a big section's LOD 1 copy and skins the drawn LOD 0 section to it (mesh to
	 * mesh), and CreateMeshCollisionAsset builds its colliders from LOD 1. Simulating every drawn vertex of the dobok
	 * (about 30,000 particles a garment against 40,000 to 60,000 collider triangles) cost about 150 ms a frame for two
	 * fighters. Remove the proxy (RemoveClothProxyLod) once the cloth and colliders are built: they keep their own copies.
	 * Returns "<lod0 verts> -> <lod1 verts> verts, sections ..." or "ERROR ...".
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString BuildClothProxyLod(USkeletalMesh* Mesh, int32 TargetVerts);

	/** Remove every LOD past 0 (the simulation proxy). Returns the LOD count left. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static int32 RemoveClothProxyLod(USkeletalMesh* Mesh);

	/** Remove cloth from every section of LOD 0. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static void RemoveAllCloth(USkeletalMesh* Mesh);

	/** Number of sections on LOD 0 and whether each uses cloth, e.g. "2 sections: [cloth, -]". */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString DescribeCloth(USkeletalMesh* Mesh);

private:
	static void RemoveUnusedClothingAssets(USkeletalMesh* Mesh);
};
