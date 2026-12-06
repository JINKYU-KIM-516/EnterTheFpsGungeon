#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FGTypes.h"
#include "FGItems.generated.h"

class UTextRenderComponent;

/** Consumable: collected as soon as the player touches it. */
UCLASS()
class AFGPickup : public AActor
{
	GENERATED_BODY()

public:
	AFGPickup();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	static AFGPickup* SpawnPickup(UWorld* World, const FVector& Location, EFGPickupType Type);
	static AFGPickup* SpawnRandom(UWorld* World, const FVector& Location);

	EFGPickupType Type = EFGPickupType::Heart;

private:
	UPROPERTY()
	TObjectPtr<USceneComponent> Spin;
	float Age = 0.f;
};

/** Passive item: picked up with E. */
UCLASS()
class AFGPassivePickup : public AActor
{
	GENERATED_BODY()

public:
	AFGPassivePickup();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	static AFGPassivePickup* SpawnPassive(UWorld* World, const FVector& Location, EFGPassive Passive);

	EFGPassive Passive = EFGPassive::VitalCore;

private:
	UPROPERTY()
	TObjectPtr<USceneComponent> Spin;
	UPROPERTY()
	TObjectPtr<UTextRenderComponent> Label;
	float Age = 0.f;
};

/** A gun lying on a pedestal; picked up with E. */
UCLASS()
class AFGWeaponPickup : public AActor
{
	GENERATED_BODY()

public:
	AFGWeaponPickup();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	static AFGWeaponPickup* SpawnWeapon(UWorld* World, const FVector& Location, EFGWeapon Weapon);

	EFGWeapon Weapon = EFGWeapon::SMG;

private:
	UPROPERTY()
	TObjectPtr<USceneComponent> Spin;
	UPROPERTY()
	TObjectPtr<UTextRenderComponent> Label;
	float Age = 0.f;
};

/** Opened with a key; gives a gun (weapon chest) or a passive item. */
UCLASS()
class AFGChest : public AActor
{
	GENERATED_BODY()

public:
	AFGChest();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void Open();
	bool bOpened = false;
	/** Set before BeginPlay: this chest holds a gun instead of a passive item. */
	bool bWeaponChest = false;

private:
	UPROPERTY()
	TObjectPtr<USceneComponent> Hinge;
	float LidAngle = 0.f;
};
