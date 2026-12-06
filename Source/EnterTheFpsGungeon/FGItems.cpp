#include "FGItems.h"

#include "FGCharacter.h"
#include "FGEffect.h"
#include "FGGameMode.h"
#include "FGModels.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

// ---------------------------------------------------------------------------
// Consumable pickup
// ---------------------------------------------------------------------------

AFGPickup::AFGPickup()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Movable);
	Spin = CreateDefaultSubobject<USceneComponent>(TEXT("Spin"));
	Spin->SetupAttachment(RootComponent);
}

AFGPickup* AFGPickup::SpawnPickup(UWorld* World, const FVector& Location, EFGPickupType InType)
{
	if (!World)
	{
		return nullptr;
	}
	AFGPickup* P = World->SpawnActorDeferred<AFGPickup>(AFGPickup::StaticClass(), FTransform(Location), nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (P)
	{
		P->Type = InType;
		P->FinishSpawning(FTransform(Location));
	}
	return P;
}

AFGPickup* AFGPickup::SpawnRandom(UWorld* World, const FVector& Location)
{
	const float R = FMath::FRand();
	// Hearts and keys a bit more common than the rest.
	const EFGPickupType T = R < 0.26f ? EFGPickupType::Heart : (R < 0.5f ? EFGPickupType::Key : (R < 0.68f ? EFGPickupType::Blank : (R < 0.82f ? EFGPickupType::Armor : EFGPickupType::Ammo)));
	return SpawnPickup(World, Location, T);
}

void AFGPickup::BeginPlay()
{
	Super::BeginPlay();
	switch (Type)
	{
	case EFGPickupType::Heart: FGModels::Heart(this, Spin, 52.f); break;
	case EFGPickupType::Blank: FGModels::BlankShell(this, Spin, 46.f); break;
	case EFGPickupType::Armor: FGModels::Shield(this, Spin, 52.f); break;
	case EFGPickupType::Key:   FGModels::Key(this, Spin, 56.f); break;
	case EFGPickupType::Ammo:  FGModels::AmmoBox(this, Spin, 60.f); break;
	}
}

void AFGPickup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	Spin->SetRelativeLocationAndRotation(FVector(0, 0, FMath::Sin(Age * 3.f) * 6.f), FRotator(0.f, Age * 120.f, 0.f));

	// The ammo box is taken with E (see the player's interaction), not by touch.
	if (Age < 0.4f || Type == EFGPickupType::Ammo)
	{
		return;
	}
	if (AFGCharacter* P = Cast<AFGCharacter>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		const FVector D = P->GetActorLocation() - GetActorLocation();
		if (D.Size2D() < 80.f && FMath::Abs(D.Z) < 160.f && P->TryCollect(Type))
		{
			AFGEffect::Spawn(GetWorld(), GetActorLocation(), FLinearColor(1.f, 1.f, 0.8f), 20.f, 60.f, 0.2f);
			Destroy();
		}
	}
}

// ---------------------------------------------------------------------------
// Passive pickup
// ---------------------------------------------------------------------------

AFGPassivePickup::AFGPassivePickup()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Movable);
	Spin = CreateDefaultSubobject<USceneComponent>(TEXT("Spin"));
	Spin->SetupAttachment(RootComponent);
	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(RootComponent);
	Label->SetRelativeLocation(FVector(0, 0, 70.f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextCenter);
	Label->SetWorldSize(22.f);
	Label->SetTextRenderColor(FColor::White);
}

AFGPassivePickup* AFGPassivePickup::SpawnPassive(UWorld* World, const FVector& Location, EFGPassive InPassive)
{
	if (!World)
	{
		return nullptr;
	}
	AFGPassivePickup* P = World->SpawnActorDeferred<AFGPassivePickup>(AFGPassivePickup::StaticClass(), FTransform(Location), nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (P)
	{
		P->Passive = InPassive;
		P->FinishSpawning(FTransform(Location));
	}
	return P;
}

void AFGPassivePickup::BeginPlay()
{
	Super::BeginPlay();
	const FLinearColor C = FG::PassiveColor(Passive);
	FG::AddBox(this, RootComponent, FVector(0, 0, -30.f), FVector(50.f, 50.f, 20.f), FLinearColor(0.15f, 0.12f, 0.1f), false);
	FG::AddBox(this, Spin, FVector::ZeroVector, FVector(30.f), C, false, FRotator(45.f, 0.f, 45.f));
	FG::AddMesh(this, Spin, FG::SphereMesh(), FVector::ZeroVector, FVector(38.f), C * 0.6f, false);
	Label->SetText(FText::FromString(FG::PassiveName(Passive)));
}

void AFGPassivePickup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	Spin->SetRelativeLocationAndRotation(FVector(0, 0, 10.f + FMath::Sin(Age * 2.5f) * 6.f), FRotator(0.f, Age * 90.f, 0.f));
	// Keep the label facing the player.
	if (APawn* P = UGameplayStatics::GetPlayerPawn(this, 0))
	{
		FVector To = P->GetActorLocation() - Label->GetComponentLocation();
		To.Z = 0.f;
		if (!To.IsNearlyZero())
		{
			Label->SetWorldRotation(FRotator(0.f, To.Rotation().Yaw, 0.f));
		}
	}
}

// ---------------------------------------------------------------------------
// Chest
// ---------------------------------------------------------------------------

AFGChest::AFGChest()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Movable);
	Hinge = CreateDefaultSubobject<USceneComponent>(TEXT("Hinge"));
	Hinge->SetupAttachment(RootComponent);
	Hinge->SetRelativeLocation(FVector(-40.f, 0.f, 60.f)); // back top edge
}

void AFGChest::BeginPlay()
{
	Super::BeginPlay();
	// Weapon chests are dark steel with silver bands; item chests are wood with gold bands.
	const FLinearColor Wood = bWeaponChest ? FLinearColor(0.12f, 0.13f, 0.16f) : FLinearColor(0.35f, 0.18f, 0.06f);
	const FLinearColor Band = bWeaponChest ? FLinearColor(0.7f, 0.72f, 0.78f) : FLinearColor(0.75f, 0.6f, 0.15f);
	FG::AddBox(this, RootComponent, FVector(0, 0, 30.f), FVector(80.f, 120.f, 60.f), Wood, true);
	FG::AddBox(this, RootComponent, FVector(0, -45.f, 30.f), FVector(82.f, 8.f, 62.f), Band, false);
	FG::AddBox(this, RootComponent, FVector(0, 45.f, 30.f), FVector(82.f, 8.f, 62.f), Band, false);
	// Lid, hinged at the back
	FG::AddBox(this, Hinge, FVector(41.f, 0, 10.f), FVector(84.f, 124.f, 20.f), Wood, false);
	FG::AddBox(this, Hinge, FVector(84.f, 0, 2.f), FVector(6.f, 18.f, 22.f), Band, false);
}

void AFGChest::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bOpened && LidAngle < 100.f)
	{
		LidAngle = FMath::Min(100.f, LidAngle + DeltaSeconds * 260.f);
		Hinge->SetRelativeRotation(FRotator(LidAngle, 0.f, 0.f));
	}
}

void AFGChest::Open()
{
	if (bOpened)
	{
		return;
	}
	bOpened = true;
	const FVector Front = GetActorLocation() + GetActorForwardVector() * 130.f + FVector(0, 0, 50.f);
	AFGEffect::Spawn(GetWorld(), GetActorLocation() + FVector(0, 0, 80.f), FLinearColor(1.f, 0.9f, 0.4f), 30.f, 120.f, 0.4f);
	AFGGameMode* GM = GetWorld()->GetAuthGameMode<AFGGameMode>();
	if (!GM)
	{
		return;
	}
	bool bOk = false;
	if (bWeaponChest)
	{
		const EFGWeapon W = GM->DrawWeapon(bOk);
		if (bOk)
		{
			AFGWeaponPickup::SpawnWeapon(GetWorld(), Front, W);
			return;
		}
	}
	// Item chest, or a weapon chest when every gun is already owned.
	const EFGPassive P = GM->DrawPassive(bOk);
	if (bOk)
	{
		AFGPassivePickup::SpawnPassive(GetWorld(), Front, P);
	}
	else
	{
		AFGPickup::SpawnRandom(GetWorld(), Front);
	}
}

// ---------------------------------------------------------------------------
// Weapon pickup
// ---------------------------------------------------------------------------

AFGWeaponPickup::AFGWeaponPickup()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Movable);
	Spin = CreateDefaultSubobject<USceneComponent>(TEXT("Spin"));
	Spin->SetupAttachment(RootComponent);
	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(RootComponent);
	Label->SetRelativeLocation(FVector(0, 0, 70.f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextCenter);
	Label->SetWorldSize(22.f);
	Label->SetTextRenderColor(FColor(255, 230, 170));
}

AFGWeaponPickup* AFGWeaponPickup::SpawnWeapon(UWorld* World, const FVector& Location, EFGWeapon InWeapon)
{
	if (!World)
	{
		return nullptr;
	}
	AFGWeaponPickup* P = World->SpawnActorDeferred<AFGWeaponPickup>(AFGWeaponPickup::StaticClass(), FTransform(Location), nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (P)
	{
		P->Weapon = InWeapon;
		P->FinishSpawning(FTransform(Location));
	}
	return P;
}

void AFGWeaponPickup::BeginPlay()
{
	Super::BeginPlay();
	FG::AddBox(this, RootComponent, FVector(0, 0, -30.f), FVector(60.f, 60.f, 20.f), FLinearColor(0.12f, 0.12f, 0.14f), false);
	USceneComponent* Model = NewObject<USceneComponent>(this);
	Model->SetupAttachment(Spin);
	Model->SetRelativeScale3D(FVector(1.3f));
	Model->RegisterComponent();
	AddInstanceComponent(Model);
	FG::BuildWeaponModel(this, Model, Weapon);
	Label->SetText(FText::FromString(FG::WeaponName(Weapon)));
}

void AFGWeaponPickup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	Spin->SetRelativeLocationAndRotation(FVector(0, 0, 12.f + FMath::Sin(Age * 2.5f) * 6.f), FRotator(0.f, Age * 70.f, 0.f));
	if (APawn* P = UGameplayStatics::GetPlayerPawn(this, 0))
	{
		FVector To = P->GetActorLocation() - Label->GetComponentLocation();
		To.Z = 0.f;
		if (!To.IsNearlyZero())
		{
			Label->SetWorldRotation(FRotator(0.f, To.Rotation().Yaw, 0.f));
		}
	}
}
