#pragma once

#include "CoreMinimal.h"
#include "FGTypes.generated.h"

class AActor;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;

UENUM()
enum class EFGPickupType : uint8
{
	Heart,
	Blank,
	Armor,
	Key,
	Ammo   // picked up with E: refills ammo
};

UENUM()
enum class EFGPassive : uint8
{
	VitalCore,
	HonedRounds,
	LethalRounds,
	LeadSlugs,
	TitanBreaker,
	SilverRounds,
	PhoenixEmber,
	IronHeart,
	EchoRounds,
	Count UMETA(Hidden)
};

UENUM()
enum class EFGRoomType : uint8
{
	Start,
	Combat,
	Boss,
	Hole,
	Chest
};

UENUM()
enum class EFGEnemyKind : uint8
{
	Grunt,          // shoots straight at the player
	Marksman,       // like Grunt, leads its shots
	Scatter,        // fires three bullets
	ScatterMarksman,// three bullets, leads its shots
	Bomber          // rolls in and explodes
};

UENUM()
enum class EFGWeapon : uint8
{
	Pistol,
	SMG,
	Bazooka,
	Sniper,
	Shotgun,
	Count UMETA(Hidden)
};

/** Fixed numbers for each gun. */
struct FFGWeaponStats
{
	const TCHAR* Name;
	float FireInterval;  // seconds between shots
	int32 MagSize;
	float ReloadTime;
	float Damage;
	float BulletSpeed;
	float BulletRadius;
	float Spread;        // degrees, random cone
	int32 Pierce;        // extra enemies a bullet can pass through
	bool bRocket;        // explodes on impact
	float BlastRadius;
	int32 Pellets;       // bullets per shot
	int32 MaxReserve;    // spare rounds carried; -1 = unlimited
};

namespace FG
{
	const FFGWeaponStats& WeaponStats(EFGWeapon W);
	FString WeaponName(EFGWeapon W);
	/** Builds the gun's look from parts under Parent (barrel along +X). Returns the muzzle position. */
	FVector BuildWeaponModel(AActor* Owner, USceneComponent* Parent, EFGWeapon W);

	// Engine basic shapes (100 uu, centred pivot).
	UStaticMesh* CubeMesh();
	UStaticMesh* SphereMesh();
	UStaticMesh* CylinderMesh();
	UStaticMesh* ConeMesh();

	// A flat-colour material (cached per colour).
	UMaterialInterface* ColorMat(const FLinearColor& Color);

	// Adds a runtime mesh component. Size is in world units (the mesh is 100 uu).
	UStaticMeshComponent* AddMesh(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh,
		const FVector& Location, const FVector& Size, const FLinearColor& Color, bool bCollision,
		const FRotator& Rotation = FRotator::ZeroRotator);

	inline UStaticMeshComponent* AddBox(AActor* Owner, USceneComponent* Parent, const FVector& Center,
		const FVector& Size, const FLinearColor& Color, bool bCollision, const FRotator& Rotation = FRotator::ZeroRotator)
	{
		return AddMesh(Owner, Parent, CubeMesh(), Center, Size, Color, bCollision, Rotation);
	}

	FString PassiveName(EFGPassive P);
	FString PassiveDesc(EFGPassive P);
	FLinearColor PassiveColor(EFGPassive P);
	FString PickupName(EFGPickupType T);

	// Shared colours
	const FLinearColor EnemyBulletColor(0.9f, 0.04f, 0.03f);
	const FLinearColor PlayerBulletColor(1.0f, 0.85f, 0.05f);
}
