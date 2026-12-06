#include "FGTypes.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/Package.h"

namespace FG
{
	UStaticMesh* CubeMesh() { return LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")); }
	UStaticMesh* SphereMesh() { return LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")); }
	UStaticMesh* CylinderMesh() { return LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")); }
	UStaticMesh* ConeMesh() { return LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")); }

	UMaterialInterface* ColorMat(const FLinearColor& Color)
	{
		static TMap<uint32, UMaterialInstanceDynamic*> Cache;
		const uint32 Key = Color.ToFColor(false).ToPackedARGB();
		if (UMaterialInstanceDynamic** Found = Cache.Find(Key))
		{
			if (IsValid(*Found))
			{
				return *Found;
			}
		}

		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (!Base)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, GetTransientPackage());
		Mid->SetVectorParameterValue(TEXT("Color"), Color);
		Mid->AddToRoot();
		Cache.Add(Key, Mid);
		return Mid;
	}

	UStaticMeshComponent* AddMesh(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh,
		const FVector& Location, const FVector& Size, const FLinearColor& Color, bool bCollision, const FRotator& Rotation)
	{
		check(Owner);
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(Mesh);
		C->SetMaterial(0, ColorMat(Color));
		C->SetCastShadow(false);
		C->SetCollisionProfileName(bCollision ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
		C->SetGenerateOverlapEvents(false);
		C->SetupAttachment(Parent ? Parent : Owner->GetRootComponent());
		C->SetRelativeLocationAndRotation(Location, Rotation);
		C->SetRelativeScale3D(Size / 100.f);
		C->RegisterComponent();
		Owner->AddInstanceComponent(C);
		return C;
	}

	FString PassiveName(EFGPassive P)
	{
		switch (P)
		{
		case EFGPassive::VitalCore:    return TEXT("Vital Core");
		case EFGPassive::HonedRounds:  return TEXT("Honed Rounds");
		case EFGPassive::LethalRounds: return TEXT("Lethal Rounds");
		case EFGPassive::LeadSlugs:    return TEXT("Lead Slugs");
		case EFGPassive::TitanBreaker: return TEXT("Titan Breaker");
		case EFGPassive::SilverRounds: return TEXT("Silver Rounds");
		case EFGPassive::PhoenixEmber: return TEXT("Phoenix Ember");
		case EFGPassive::IronHeart:    return TEXT("Iron Heart");
		case EFGPassive::EchoRounds:   return TEXT("Echo Rounds");
		default:                       return TEXT("?");
		}
	}

	FString PassiveDesc(EFGPassive P)
	{
		switch (P)
		{
		case EFGPassive::VitalCore:    return TEXT("+2 max health");
		case EFGPassive::HonedRounds:  return TEXT("+25% damage");
		case EFGPassive::LethalRounds: return TEXT("+50% damage");
		case EFGPassive::LeadSlugs:    return TEXT("+25% damage, bullets 25% bigger and 25% slower");
		case EFGPassive::TitanBreaker: return TEXT("+100% damage to bosses");
		case EFGPassive::SilverRounds: return TEXT("+25% damage, +50% damage to bosses");
		case EFGPassive::PhoenixEmber: return TEXT("Cheat death once and fully heal");
		case EFGPassive::IronHeart:    return TEXT("+2 max health, +25% damage, +20% speed, full heal");
		case EFGPassive::EchoRounds:   return TEXT("25% chance to fire an extra shot");
		default:                       return TEXT("");
		}
	}

	FLinearColor PassiveColor(EFGPassive P)
	{
		switch (P)
		{
		case EFGPassive::VitalCore:    return FLinearColor(0.9f, 0.1f, 0.15f);
		case EFGPassive::HonedRounds:  return FLinearColor(0.9f, 0.7f, 0.1f);
		case EFGPassive::LethalRounds: return FLinearColor(0.5f, 0.0f, 0.0f);
		case EFGPassive::LeadSlugs:    return FLinearColor(0.25f, 0.25f, 0.3f);
		case EFGPassive::TitanBreaker: return FLinearColor(0.6f, 0.1f, 0.7f);
		case EFGPassive::SilverRounds: return FLinearColor(0.8f, 0.8f, 0.85f);
		case EFGPassive::PhoenixEmber: return FLinearColor(1.0f, 0.4f, 0.0f);
		case EFGPassive::IronHeart:    return FLinearColor(0.4f, 0.4f, 0.45f);
		case EFGPassive::EchoRounds:   return FLinearColor(0.1f, 0.8f, 0.7f);
		default:                       return FLinearColor::White;
		}
	}

	FString PickupName(EFGPickupType T)
	{
		switch (T)
		{
		case EFGPickupType::Heart: return TEXT("Heart");
		case EFGPickupType::Blank: return TEXT("Blank");
		case EFGPickupType::Armor: return TEXT("Armor");
		case EFGPickupType::Key:   return TEXT("Key");
		case EFGPickupType::Ammo:  return TEXT("Ammo Box");
		default:                   return TEXT("?");
		}
	}
}

namespace FG
{
	const FFGWeaponStats& WeaponStats(EFGWeapon W)
	{
		//                                  Name            Interval Mag Reload Dmg   Speed  Radius Spread Pierce Rocket Blast Pellets Reserve
		static const FFGWeaponStats Pistol  { TEXT("Pistol"),       0.18f,  8, 1.1f, 10.f, 4000.f, 6.f, 1.2f, 0, false, 0.f,   1,  -1 };
		static const FFGWeaponStats Smg     { TEXT("SMG"),          0.07f, 32, 1.6f, 4.7f, 4200.f, 5.f, 2.5f, 0, false, 0.f,   1, 200 };
		static const FFGWeaponStats Bazooka { TEXT("Bazooka"),      0.6f,   1, 1.8f, 40.f, 1800.f, 10.f, 0.f, 0, true,  360.f, 1,  20 };
		static const FFGWeaponStats Sniper  { TEXT("Sniper Rifle"), 1.0f,   4, 2.0f, 45.f, 9000.f, 5.f, 0.f,  1, false, 0.f,   1,  50 };
		static const FFGWeaponStats Shotgun { TEXT("Shotgun"),      0.75f,  6, 1.9f,  6.f, 3600.f, 4.f, 7.f,  0, false, 0.f,   8, 100 };
		switch (W)
		{
		case EFGWeapon::SMG:     return Smg;
		case EFGWeapon::Bazooka: return Bazooka;
		case EFGWeapon::Sniper:  return Sniper;
		case EFGWeapon::Shotgun: return Shotgun;
		default:                 return Pistol;
		}
	}

	FString WeaponName(EFGWeapon W)
	{
		return WeaponStats(W).Name;
	}

	FVector BuildWeaponModel(AActor* Owner, USceneComponent* Parent, EFGWeapon W)
	{
		const FLinearColor Dark(0.05f, 0.05f, 0.06f);
		const FLinearColor Metal(0.25f, 0.25f, 0.28f);
		const FLinearColor Wood(0.32f, 0.16f, 0.06f);
		const FRotator AlongX(90.f, 0.f, 0.f); // cylinders run along +X
		switch (W)
		{
		case EFGWeapon::SMG:
			AddBox(Owner, Parent, FVector(6.f, 0.f, 2.f), FVector(40.f, 6.f, 9.f), Metal, false);          // receiver
			AddMesh(Owner, Parent, CylinderMesh(), FVector(32.f, 0.f, 3.f), FVector(4.f, 4.f, 16.f), Dark, false, AlongX); // barrel
			AddBox(Owner, Parent, FVector(10.f, 0.f, -12.f), FVector(5.f, 4.f, 22.f), Dark, false, FRotator(-8.f, 0.f, 0.f)); // long magazine
			AddBox(Owner, Parent, FVector(-6.f, 0.f, -8.f), FVector(7.f, 4.5f, 12.f), Dark, false, FRotator(-12.f, 0.f, 0.f)); // grip
			AddBox(Owner, Parent, FVector(-20.f, 0.f, 1.f), FVector(14.f, 3.f, 4.f), Dark, false);          // stock bar
			AddBox(Owner, Parent, FVector(0.f, 0.f, 8.f), FVector(10.f, 2.f, 3.f), Dark, false);            // sight rail
			return FVector(41.f, 0.f, 3.f);
		case EFGWeapon::Bazooka:
		{
			const FLinearColor Olive(0.16f, 0.2f, 0.08f);
			AddMesh(Owner, Parent, CylinderMesh(), FVector(10.f, 0.f, 4.f), FVector(16.f, 16.f, 80.f), Olive, false, AlongX); // tube
			AddMesh(Owner, Parent, CylinderMesh(), FVector(49.f, 0.f, 4.f), FVector(19.f, 19.f, 5.f), Dark, false, AlongX);   // front ring
			AddMesh(Owner, Parent, CylinderMesh(), FVector(-29.f, 0.f, 4.f), FVector(19.f, 19.f, 5.f), Dark, false, AlongX);  // rear ring
			AddBox(Owner, Parent, FVector(4.f, 0.f, -9.f), FVector(6.f, 4.f, 12.f), Dark, false, FRotator(-10.f, 0.f, 0.f)); // grip
			AddBox(Owner, Parent, FVector(18.f, 0.f, -8.f), FVector(5.f, 4.f, 10.f), Dark, false);         // front grip
			AddBox(Owner, Parent, FVector(6.f, -9.f, 12.f), FVector(10.f, 3.f, 6.f), Dark, false);          // sight
			return FVector(52.f, 0.f, 4.f);
		}
		case EFGWeapon::Sniper:
			AddBox(Owner, Parent, FVector(4.f, 0.f, 2.f), FVector(32.f, 6.f, 8.f), Metal, false);          // receiver
			AddMesh(Owner, Parent, CylinderMesh(), FVector(48.f, 0.f, 3.f), FVector(3.5f, 3.5f, 58.f), Dark, false, AlongX); // long barrel
			AddMesh(Owner, Parent, CylinderMesh(), FVector(4.f, 0.f, 11.f), FVector(6.f, 6.f, 22.f), Dark, false, AlongX);  // scope
			AddMesh(Owner, Parent, CylinderMesh(), FVector(16.f, 0.f, 11.f), FVector(8.f, 8.f, 3.f), Dark, false, AlongX);  // scope lens ring
			AddBox(Owner, Parent, FVector(-22.f, 0.f, -2.f), FVector(22.f, 5.f, 10.f), Wood, false, FRotator(-6.f, 0.f, 0.f)); // stock
			AddBox(Owner, Parent, FVector(-2.f, 0.f, -8.f), FVector(7.f, 4.5f, 11.f), Wood, false, FRotator(-14.f, 0.f, 0.f)); // grip
			AddBox(Owner, Parent, FVector(10.f, 0.f, -5.f), FVector(5.f, 4.f, 6.f), Dark, false);          // magazine
			return FVector(78.f, 0.f, 3.f);
		case EFGWeapon::Shotgun:
		{
			// Pump shotgun: barrel over a tube magazine, wooden pump and stock.
			AddBox(Owner, Parent, FVector(0.f, 0.f, 2.f), FVector(26.f, 7.f, 9.f), Metal, false);                     // receiver
			AddMesh(Owner, Parent, CylinderMesh(), FVector(30.f, 0.f, 4.f), FVector(5.f, 5.f, 40.f), Dark, false, AlongX); // barrel
			AddMesh(Owner, Parent, CylinderMesh(), FVector(26.f, 0.f, -2.f), FVector(4.5f, 4.5f, 32.f), Dark, false, AlongX); // tube
			AddMesh(Owner, Parent, CylinderMesh(), FVector(22.f, 0.f, -2.f), FVector(8.f, 8.f, 16.f), Wood, false, AlongX);  // pump
			AddBox(Owner, Parent, FVector(-20.f, 0.f, -2.f), FVector(20.f, 6.f, 10.f), Wood, false, FRotator(-8.f, 0.f, 0.f)); // stock
			AddBox(Owner, Parent, FVector(-6.f, 0.f, -8.f), FVector(7.f, 4.5f, 11.f), Wood, false, FRotator(-14.f, 0.f, 0.f)); // grip
			AddBox(Owner, Parent, FVector(48.f, 0.f, 7.f), FVector(2.f, 1.5f, 2.f), Metal, false);                    // bead sight
			return FVector(51.f, 0.f, 4.f);
		}
		default: // Pistol
		{
			const FLinearColor Grip(0.25f, 0.12f, 0.05f);
			AddBox(Owner, Parent, FVector(8.f, 0.f, 3.f), FVector(36.f, 5.f, 6.f), Metal, false);   // slide
			AddBox(Owner, Parent, FVector(4.f, 0.f, -1.f), FVector(28.f, 4.5f, 4.f), Dark, false);  // frame
			AddBox(Owner, Parent, FVector(-4.f, 0.f, -9.f), FVector(8.f, 4.5f, 14.f), Grip, false, FRotator(-12.f, 0.f, 0.f)); // grip
			AddMesh(Owner, Parent, CylinderMesh(), FVector(27.f, 0.f, 3.f), FVector(3.f, 3.f, 4.f), Dark, false, AlongX); // muzzle
			AddBox(Owner, Parent, FVector(-8.f, 0.f, 7.f), FVector(2.f, 3.f, 2.f), Dark, false);    // rear sight
			AddBox(Owner, Parent, FVector(24.f, 0.f, 7.f), FVector(2.f, 1.5f, 2.f), Dark, false);   // front sight
			return FVector(30.f, 0.f, 3.f);
		}
		}
	}
}
