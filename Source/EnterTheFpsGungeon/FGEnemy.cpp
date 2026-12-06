#include "FGEnemy.h"

#include "AIController.h"
#include "FGCharacter.h"
#include "FGEffect.h"
#include "FGFx.h"
#include "FGGameMode.h"
#include "FGProjectile.h"
#include "FGSound.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"

// ---------------------------------------------------------------------------
// Base
// ---------------------------------------------------------------------------

AFGEnemyBase::AFGEnemyBase()
{
	PrimaryActorTick.bCanEverTick = true;
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->MaxWalkSpeed = 260.f;
	GetCharacterMovement()->MaxAcceleration = 1500.f;
	GetCapsuleComponent()->InitCapsuleSize(40.f, 70.f);

	Visual = CreateDefaultSubobject<USceneComponent>(TEXT("Visual"));
	Visual->SetupAttachment(GetCapsuleComponent());
}

void AFGEnemyBase::BeginPlay()
{
	Super::BeginPlay();
	const float Scale = 1.f + 0.25f * (Floor - 1);
	MaxHP *= Scale;
	HP = MaxHP;
	VisualBaseScale = Visual->GetRelativeScale3D();
}

void AFGEnemyBase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	if (HitFlash > 0.f)
	{
		HitFlash = FMath::Max(0.f, HitFlash - DeltaSeconds);
		Visual->SetRelativeScale3D(VisualBaseScale * (1.f + HitFlash * 1.2f));
	}
}

AFGCharacter* AFGEnemyBase::GetPlayer() const
{
	return Cast<AFGCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
}

void AFGEnemyBase::TakeHit(float Damage)
{
	if (bDead)
	{
		return;
	}
	HP -= Damage;
	FGSound::Play(this, EFGSound::EnemyHit, 0.35f);
	HitFlash = 0.12f;
	if (HP <= 0.f)
	{
		Die();
	}
}

void AFGEnemyBase::Die()
{
	if (bDead)
	{
		return;
	}
	bDead = true;
	const FVector Loc = GetActorLocation();
	for (int32 i = 0; i < 5; ++i)
	{
		AFGEffect::Spawn(GetWorld(), Loc + FMath::VRand() * 30.f, FLinearColor(0.35f, 0.35f, 0.35f), 30.f, 90.f, 0.5f,
			FMath::VRand() * 120.f + FVector(0, 0, 80.f));
	}
	Destroy();
}

FVector AFGEnemyBase::PlayerAimPoint() const
{
	if (AFGCharacter* P = GetPlayer())
	{
		return P->GetActorLocation() + FVector(0, 0, 20.f);
	}
	return GetActorLocation() + GetActorForwardVector() * 100.f;
}

FVector AFGEnemyBase::PredictAim(const FVector& From, float Speed) const
{
	AFGCharacter* P = GetPlayer();
	if (!P)
	{
		return PlayerAimPoint();
	}
	const FVector Target = PlayerAimPoint();
	FVector V = P->GetVelocity();
	V.Z = 0.f;
	const FVector D = Target - From;

	// Solve |D + V t| = Speed * t for the smallest positive t.
	const float A = V.Dot(V) - Speed * Speed;
	const float B = 2.f * D.Dot(V);
	const float C = D.Dot(D);
	float T = 0.f;
	if (FMath::Abs(A) < KINDA_SMALL_NUMBER)
	{
		T = FMath::Abs(B) > KINDA_SMALL_NUMBER ? -C / B : 0.f;
	}
	else
	{
		const float Disc = B * B - 4.f * A * C;
		if (Disc >= 0.f)
		{
			const float S = FMath::Sqrt(Disc);
			const float T1 = (-B - S) / (2.f * A);
			const float T2 = (-B + S) / (2.f * A);
			T = (T1 > 0.f && T2 > 0.f) ? FMath::Min(T1, T2) : FMath::Max(T1, T2);
		}
	}
	T = FMath::Clamp(T, 0.f, 3.f);
	return Target + V * T;
}

void AFGEnemyBase::FireBullet(const FVector& From, const FVector& Direction)
{
	AFGProjectile::Fire(GetWorld(), this, true, From, Direction.GetSafeNormal() * BulletSpeed(), 16.f, 1.f);
	if (Clock - LastShotSound > 0.05f)
	{
		LastShotSound = Clock;
		FGSound::Play(this, EFGSound::EnemyShot, IsBoss() ? 0.45f : 0.35f, &From);
	}
}

void AFGEnemyBase::FacePlayer()
{
	if (AFGCharacter* P = GetPlayer())
	{
		FVector To = P->GetActorLocation() - GetActorLocation();
		To.Z = 0.f;
		if (!To.IsNearlyZero())
		{
			SetActorRotation(FRotator(0.f, To.Rotation().Yaw, 0.f));
		}
	}
}

// ---------------------------------------------------------------------------
// Shooter
// ---------------------------------------------------------------------------

AFGShooterEnemy::AFGShooterEnemy()
{
	Tilt = CreateDefaultSubobject<USceneComponent>(TEXT("Tilt"));
	Tilt->SetupAttachment(Visual);
	Tilt->SetRelativeLocation(FVector(0.f, 0.f, -70.f)); // pivot at the feet so it rocks like it's waddling
}

void AFGShooterEnemy::BeginPlay()
{
	bShotgun = Kind == EFGEnemyKind::Scatter || Kind == EFGEnemyKind::ScatterMarksman;
	bPredict = Kind == EFGEnemyKind::Marksman || Kind == EFGEnemyKind::ScatterMarksman;
	MaxHP = bShotgun ? 40.f : 30.f;

	FLinearColor Body;
	switch (Kind)
	{
	case EFGEnemyKind::Marksman:        Body = FLinearColor(0.55f, 0.47f, 0.18f); break; // faded yellow
	case EFGEnemyKind::Scatter:         Body = FLinearColor(0.85f, 0.08f, 0.05f); break; // red
	case EFGEnemyKind::ScatterMarksman: Body = FLinearColor(0.5f, 0.17f, 0.14f); break;  // faded red
	default:                            Body = FLinearColor(0.95f, 0.75f, 0.08f); break; // yellow
	}
	const FLinearColor Dark(0.06f, 0.06f, 0.07f);
	const FLinearColor Brass(0.6f, 0.4f, 0.12f);

	// Bullet-shaped body: casing, rounded tip and a rim, standing on its base.
	FG::AddMesh(this, Tilt, FG::CylinderMesh(), FVector(0, 0, 55.f), FVector(70.f, 70.f, 90.f), Body, false);
	// Head (the bullet's tip) is gray for every shooter type.
	FG::AddMesh(this, Tilt, FG::SphereMesh(), FVector(0, 0, 100.f), FVector(70.f, 70.f, 80.f), FLinearColor(0.5f, 0.5f, 0.53f), false);
	FG::AddMesh(this, Tilt, FG::CylinderMesh(), FVector(0, 0, 8.f), FVector(76.f, 76.f, 16.f), Brass, false);

	const int32 NumBarrels = bShotgun ? 3 : 1;
	for (int32 i = 0; i < NumBarrels; ++i)
	{
		const float Y = NumBarrels == 1 ? 0.f : (i - 1) * 20.f;
		const float Yaw = NumBarrels == 1 ? 0.f : (i - 1) * 12.f;
		FG::AddMesh(this, Tilt, FG::CylinderMesh(), FVector(50.f, Y, 55.f), FVector(16.f, 16.f, 46.f), Dark, false,
			FRotator(-90.f, Yaw, 0.f));
		USceneComponent* M = NewObject<USceneComponent>(this);
		M->SetupAttachment(Tilt);
		M->SetRelativeLocation(FVector(78.f, Y * 1.3f, 55.f));
		M->RegisterComponent();
		AddInstanceComponent(M);
		Muzzles.Add(M);
	}

	FireCooldown = FMath::FRandRange(0.8f, 2.0f);
	Super::BeginPlay();
}

void AFGShooterEnemy::Die()
{
	StartTopple(Tilt);
}

void AFGEnemyBase::StartTopple(USceneComponent* Pivot)
{
	if (bDead)
	{
		return;
	}
	// Keep the body around for the death animation instead of vanishing at once.
	bDead = true;
	DeathTime = 0.f;
	TopplePivot = Pivot;
	FallSide = FMath::RandBool() ? 1.f : -1.f;
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	HitFlash = 0.f;
	Visual->SetRelativeScale3D(VisualBaseScale);

	TArray<UStaticMeshComponent*> Meshes;
	GetComponents<UStaticMeshComponent>(Meshes);
	for (UStaticMeshComponent* M : Meshes)
	{
		if (UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(M->GetMaterial(0)))
		{
			BodyColors.Add({ M, Mid->K2_GetVectorParameterValue(TEXT("Color")) });
		}
	}
	DarkenModel(0.5f);
}

void AFGEnemyBase::DarkenModel(float Factor)
{
	for (const TPair<TWeakObjectPtr<UStaticMeshComponent>, FLinearColor>& Entry : BodyColors)
	{
		if (UStaticMeshComponent* M = Entry.Key.Get())
		{
			// Blend toward a dull charcoal so the body clearly reads as dead.
			FLinearColor C = FMath::Lerp(Entry.Value, FLinearColor(0.04f, 0.035f, 0.03f), Factor);
			C.A = 1.f;
			M->SetMaterial(0, FG::ColorMat(C));
		}
	}
}

void AFGEnemyBase::TickDeath(float DeltaSeconds)
{
	DeathTime += DeltaSeconds;
	const float BodyHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float Big = IsBoss() ? 1.5f : 1.f; // the boss falls and sinks a bit slower
	// 0 - 0.4 s: topple over sideways while going dark.
	const float Fall = FMath::Clamp(DeathTime / (0.4f * Big), 0.f, 1.f);
	const float Eased = 1.f - FMath::Square(1.f - Fall);
	if (USceneComponent* Pivot = TopplePivot.Get())
	{
		Pivot->SetRelativeRotation(FRotator(0.f, 0.f, FallSide * 90.f * Eased));
	}
	if (DarkStep == 0 && DeathTime > 0.15f * Big) { DarkStep = 1; DarkenModel(0.75f); }
	if (DarkStep == 1 && DeathTime > 0.3f * Big)  { DarkStep = 2; DarkenModel(0.94f); }
	if (DarkStep == 2 && DeathTime > 0.4f * Big)
	{
		DarkStep = 3;
		// Dust where the body hits the floor.
		for (int32 i = 0; i < (IsBoss() ? 8 : 3); ++i)
		{
			FGFx::SmokePuff(GetWorld(), GetActorLocation() - FVector(0, 0, BodyHeight * 0.8f) + FMath::VRand() * BodyHeight * 0.5f,
				BodyHeight * 1.2f, FMath::VRand() * 60.f + FVector(0, 0, 50.f), 0.2f, 0.9f);
		}
	}
	// Then sink into the floor and shrink away.
	const float SinkStart = 1.0f * Big;
	const float SinkTime = 0.5f * Big;
	if (DeathTime > SinkStart)
	{
		const float Out = FMath::Clamp((DeathTime - SinkStart) / SinkTime, 0.f, 1.f);
		Visual->SetRelativeLocation(FVector(0.f, 0.f, -BodyHeight * 0.6f * Out));
		Visual->SetRelativeScale3D(VisualBaseScale * (1.f - Out));
	}
	if (DeathTime > SinkStart + SinkTime)
	{
		Destroy();
	}
}

void AFGShooterEnemy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bDead)
	{
		if (DeathTime >= 0.f)
		{
			TickDeath(DeltaSeconds);
		}
		return;
	}
	AFGCharacter* P = GetPlayer();
	if (!P || P->bDead)
	{
		Tilt->SetRelativeRotation(FRotator::ZeroRotator);
		return;
	}

	FacePlayer();
	FVector To = P->GetActorLocation() - GetActorLocation();
	To.Z = 0.f;
	const float Dist = To.Size();
	const FVector Dir = To.GetSafeNormal();

	if (FireAnim >= 0.f)
	{
		// Standing still while firing; rock back from the recoil.
		FireAnim += DeltaSeconds;
		const float A = FireAnim / FireAnimLength;
		const float Rock = bShotThisAnim ? FMath::Sin(FMath::Clamp((FireAnim - 0.15f) / (FireAnimLength - 0.15f), 0.f, 1.f) * PI) : 0.f;
		Tilt->SetRelativeRotation(FRotator(Rock * 14.f - FMath::Sin(A * PI * 3.f) * Rock * 4.f, 0.f, 0.f));
		if (!bShotThisAnim && FireAnim >= 0.15f)
		{
			bShotThisAnim = true;
			Shoot();
		}
		if (FireAnim >= FireAnimLength)
		{
			FireAnim = -1.f;
			FireCooldown = FMath::FRandRange(1.3f, 2.4f) / (1.f + 0.1f * (Floor - 1));
		}
		return;
	}

	bool bMoving = false;
	if (Dist > MaxRange)
	{
		AddMovementInput(Dir, 1.f);
		bMoving = true;
	}
	else if (Dist < MinRange)
	{
		AddMovementInput(-Dir, 1.f);
		bMoving = true;
	}

	// Waddle: sway side to side while walking.
	const float Sway = bMoving ? FMath::Sin(Clock * 13.f) * 11.f : 0.f;
	Tilt->SetRelativeRotation(FRotator(0.f, 0.f, Sway));

	FireCooldown -= DeltaSeconds;
	if (FireCooldown <= 0.f && Dist < 2600.f)
	{
		FireAnim = 0.f;
		bShotThisAnim = false;
	}
}

void AFGShooterEnemy::Shoot()
{
	for (USceneComponent* M : Muzzles)
	{
		const FVector From = M->GetComponentLocation();
		const FVector Target = bPredict ? PredictAim(From, BulletSpeed()) : PlayerAimPoint();
		FVector Dir = (Target - From).GetSafeNormal();
		if (bShotgun)
		{
			// Each barrel fans out a little around the aim direction.
			const float Yaw = M->GetRelativeLocation().Y > 1.f ? 14.f : (M->GetRelativeLocation().Y < -1.f ? -14.f : 0.f);
			Dir = Dir.RotateAngleAxis(Yaw, FVector::UpVector);
		}
		FireBullet(From, Dir);
		FGFx::MuzzleFlash(GetWorld(), From, Dir, 1.6f);
		for (int32 i = 0; i < 3; ++i)
		{
			FGFx::SmokePuff(GetWorld(), From + Dir * 10.f, 30.f, Dir * 60.f + FMath::VRand() * 25.f + FVector(0, 0, 40.f), 0.3f, 0.7f);
		}
	}
}

// ---------------------------------------------------------------------------
// Bomber
// ---------------------------------------------------------------------------

AFGBomberEnemy::AFGBomberEnemy()
{
	GetCapsuleComponent()->InitCapsuleSize(45.f, 46.f);
	GetCharacterMovement()->MaxWalkSpeed = 330.f;
	Roller = CreateDefaultSubobject<USceneComponent>(TEXT("Roller"));
	Roller->SetupAttachment(Visual);
}

void AFGBomberEnemy::BeginPlay()
{
	MaxHP = 20.f;
	const FLinearColor Green(0.1f, 0.45f, 0.12f);
	const FLinearColor Metal(0.4f, 0.4f, 0.42f);
	const FLinearColor Pin(0.8f, 0.75f, 0.2f);

	FG::AddMesh(this, Roller, FG::SphereMesh(), FVector::ZeroVector, FVector(90.f), Green, false);
	// Grooves so the rolling reads clearly
	FG::AddMesh(this, Roller, FG::CylinderMesh(), FVector::ZeroVector, FVector(93.f, 93.f, 8.f), FLinearColor(0.05f, 0.25f, 0.06f), false, FRotator(0.f, 0.f, 90.f));
	// Fuse pipe tilted about 45 degrees, plus the pin ring
	USceneComponent* Pipe = NewObject<USceneComponent>(this);
	Pipe->SetupAttachment(Roller);
	Pipe->SetRelativeRotation(FRotator(0.f, 0.f, 45.f));
	Pipe->RegisterComponent();
	AddInstanceComponent(Pipe);
	FG::AddMesh(this, Pipe, FG::CylinderMesh(), FVector(0, 0, 55.f), FVector(24.f, 24.f, 34.f), Metal, false);
	FG::AddMesh(this, Pipe, FG::CylinderMesh(), FVector(0, 0, 74.f), FVector(30.f, 30.f, 6.f), Metal, false);
	FG::AddBox(this, Pipe, FVector(0, 18.f, 62.f), FVector(4.f, 20.f, 4.f), Pin, false);
	FG::AddMesh(this, Pipe, FG::CylinderMesh(), FVector(0, 32.f, 62.f), FVector(16.f, 16.f, 3.f), Pin, false, FRotator(0.f, 0.f, 90.f));

	Super::BeginPlay();
}

void AFGBomberEnemy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bDead)
	{
		return;
	}
	AFGCharacter* P = GetPlayer();
	if (Fuse >= 0.f)
	{
		Fuse += DeltaSeconds;
		const float S = 1.f + 0.35f * FMath::Clamp(Fuse / FuseTime, 0.f, 1.f);
		Visual->SetRelativeScale3D(FVector(S));
		if (Fuse >= FuseTime)
		{
			Explode();
		}
		return;
	}
	if (!P || P->bDead)
	{
		return;
	}
	FacePlayer();
	FVector To = P->GetActorLocation() - GetActorLocation();
	To.Z = 0.f;
	if (To.Size() < TriggerRange)
	{
		Fuse = 0.f;
		return;
	}
	AddMovementInput(To.GetSafeNormal(), 1.f);

	// Roll forward according to the actual ground speed.
	const float Speed = GetVelocity().Size2D();
	RollAngle -= FMath::RadiansToDegrees(Speed * DeltaSeconds / 45.f);
	RollAngle = FMath::Fmod(RollAngle, 360.f);
	Roller->SetRelativeRotation(FRotator(RollAngle, 0.f, 0.f));
}

void AFGBomberEnemy::Die()
{
	Explode();
}

void AFGBomberEnemy::Explode()
{
	if (bExploded)
	{
		return;
	}
	bExploded = true;
	bDead = true;
	const FVector Loc = GetActorLocation();
	FGSound::Play(this, EFGSound::Explosion, 1.f, &Loc);
	FGFx::Explosion(GetWorld(), Loc, BlastRadius);
	if (AFGCharacter* P = GetPlayer())
	{
		if (FVector::Dist(P->GetActorLocation(), Loc) < BlastRadius + 30.f)
		{
			P->ReceiveHit();
		}
	}

	// The blast also hurts other monsters caught in it (other bombers chain-explode).
	TArray<AFGEnemyBase*> Victims;
	for (TActorIterator<AFGEnemyBase> It(GetWorld()); It; ++It)
	{
		AFGEnemyBase* E = *It;
		if (E == this || E->bDead)
		{
			continue;
		}
		const float Reach = BlastRadius + E->GetCapsuleComponent()->GetScaledCapsuleRadius();
		if (FVector::Dist(E->GetActorLocation(), Loc) < Reach)
		{
			Victims.Add(E);
		}
	}
	const float BlastDamage = 50.f * (1.f + 0.25f * (Floor - 1));
	UE_LOG(LogTemp, Verbose, TEXT("Bomber blast hit %d other monsters"), Victims.Num());
	for (AFGEnemyBase* E : Victims)
	{
		if (IsValid(E))
		{
			E->TakeHit(BlastDamage);
		}
	}
	Destroy();
}

// ---------------------------------------------------------------------------
// Boss
// ---------------------------------------------------------------------------

AFGBoss::AFGBoss()
{
	GetCapsuleComponent()->InitCapsuleSize(120.f, 160.f);
	GetCharacterMovement()->MaxWalkSpeed = 170.f;
	Tilt = CreateDefaultSubobject<USceneComponent>(TEXT("Tilt"));
	Tilt->SetupAttachment(Visual);
	Tilt->SetRelativeLocation(FVector(0.f, 0.f, -160.f));
}

FString AFGBoss::BossName() const
{
	switch (Floor)
	{
	case 1:  return TEXT("Brass Warden");
	case 2:  return TEXT("Twin Barrel Tyrant");
	default: return TEXT("The Iron Colossus");
	}
}

void AFGBoss::BeginPlay()
{
	MaxHP = Floor == 1 ? 450.f : (Floor == 2 ? 520.f : 600.f); // the base class also scales by floor
	FLinearColor Body, Trim;
	switch (Floor)
	{
	case 1:  Body = FLinearColor(0.7f, 0.5f, 0.15f); Trim = FLinearColor(0.35f, 0.22f, 0.05f); break;
	case 2:  Body = FLinearColor(0.5f, 0.06f, 0.06f); Trim = FLinearColor(0.15f, 0.15f, 0.15f); break;
	default: Body = FLinearColor(0.32f, 0.34f, 0.38f); Trim = FLinearColor(0.7f, 0.1f, 0.05f); break;
	}
	const FLinearColor Dark(0.05f, 0.05f, 0.05f);

	FG::AddMesh(this, Tilt, FG::CylinderMesh(), FVector(0, 0, 120.f), FVector(230.f, 230.f, 220.f), Body, false);
	// Floor 1 and 2 bosses have a gray head like the regular shooters.
	const FLinearColor Head = Floor <= 2 ? FLinearColor(0.5f, 0.5f, 0.53f) : Body;
	FG::AddMesh(this, Tilt, FG::SphereMesh(), FVector(0, 0, 230.f), FVector(230.f, 230.f, 180.f), Head, false);
	FG::AddMesh(this, Tilt, FG::CylinderMesh(), FVector(0, 0, 15.f), FVector(250.f, 250.f, 30.f), Trim, false);
	FG::AddMesh(this, Tilt, FG::CylinderMesh(), FVector(0, 0, 200.f), FVector(240.f, 240.f, 18.f), Trim, false);

	const int32 NumBarrels = Floor == 1 ? 1 : (Floor == 2 ? 2 : 4);
	for (int32 i = 0; i < NumBarrels; ++i)
	{
		const float Y = NumBarrels == 1 ? 0.f : FMath::Lerp(-70.f, 70.f, float(i) / (NumBarrels - 1));
		FG::AddMesh(this, Tilt, FG::CylinderMesh(), FVector(130.f, Y, 130.f), FVector(40.f, 40.f, 80.f), Dark, false, FRotator(-90.f, 0.f, 0.f));
		USceneComponent* M = NewObject<USceneComponent>(this);
		M->SetupAttachment(Tilt);
		M->SetRelativeLocation(FVector(180.f, Y, 130.f));
		M->RegisterComponent();
		AddInstanceComponent(M);
		Muzzles.Add(M);
	}

	Super::BeginPlay();

	if (AFGGameMode* GM = GetWorld()->GetAuthGameMode<AFGGameMode>())
	{
		GM->CurrentBoss = this;
	}
}

void AFGBoss::FireRing(int32 Count, float Offset)
{
	const FVector Center = GetActorLocation() + FVector(0, 0, -30.f);
	for (int32 i = 0; i < Count; ++i)
	{
		const float Ang = Offset + 360.f * i / Count;
		const FVector Dir = FVector::ForwardVector.RotateAngleAxis(Ang, FVector::UpVector);
		FireBullet(Center + Dir * 140.f, Dir);
	}
}

void AFGBoss::FireFan(int32 Count, float Spread, bool bLead)
{
	for (USceneComponent* M : Muzzles)
	{
		const FVector From = M->GetComponentLocation();
		const FVector Target = bLead ? PredictAim(From, BulletSpeed()) : PlayerAimPoint();
		const FVector Dir = (Target - From).GetSafeNormal();
		for (int32 i = 0; i < Count; ++i)
		{
			const float Yaw = Count == 1 ? 0.f : FMath::Lerp(-Spread * 0.5f, Spread * 0.5f, float(i) / (Count - 1));
			FireBullet(From, Dir.RotateAngleAxis(Yaw, FVector::UpVector));
		}
		AFGEffect::Spawn(GetWorld(), From, FLinearColor(0.5f, 0.5f, 0.5f), 30.f, 80.f, 0.5f, Dir * 80.f + FVector(0, 0, 50.f));
	}
}

void AFGBoss::StartPattern()
{
	// Floor 1: ring, aimed burst. Floor 2 adds spiral and fan. Floor 3 adds the double ring.
	const int32 NumPatterns = Floor == 1 ? 2 : (Floor == 2 ? 4 : 5);
	int32 Next = FMath::RandRange(0, NumPatterns - 1);
	if (Next == Pattern)
	{
		Next = (Next + 1) % NumPatterns;
	}
	Pattern = Next;
	PatternTime = 0.f;
	StepTimer = 0.f;
	Steps = 0;
}

void AFGBoss::Die()
{
	StartTopple(Tilt);
}

void AFGBoss::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bDead)
	{
		if (DeathTime >= 0.f)
		{
			TickDeath(DeltaSeconds);
		}
		return;
	}
	AFGCharacter* P = GetPlayer();
	if (!P || P->bDead)
	{
		return;
	}
	FacePlayer();

	// Keep a middle distance and drift sideways.
	FVector To = P->GetActorLocation() - GetActorLocation();
	To.Z = 0.f;
	const float Dist = To.Size();
	const FVector Dir = To.GetSafeNormal();
	StrafeTimer -= DeltaSeconds;
	if (StrafeTimer <= 0.f)
	{
		StrafeSign = -StrafeSign;
		StrafeTimer = FMath::FRandRange(1.5f, 3.f);
	}
	FVector Move = FVector::CrossProduct(Dir, FVector::UpVector) * StrafeSign * 0.6f;
	if (Dist > 1400.f) Move += Dir;
	else if (Dist < 700.f) Move -= Dir;
	AddMovementInput(Move.GetSafeNormal(), 1.f);
	Tilt->SetRelativeRotation(FRotator(0.f, 0.f, FMath::Sin(Clock * 4.f) * 4.f));

	const float Haste = 1.f + 0.15f * (Floor - 1);
	if (Pattern < 0)
	{
		PatternDelay -= DeltaSeconds;
		if (PatternDelay <= 0.f)
		{
			StartPattern();
		}
		return;
	}

	PatternTime += DeltaSeconds;
	StepTimer -= DeltaSeconds;
	bool bDone = false;
	switch (Pattern)
	{
	case 0: // Ring bursts
		if (StepTimer <= 0.f)
		{
			FireRing(14 + 4 * Floor, Steps * 9.f);
			Steps++;
			StepTimer = 0.55f / Haste;
		}
		bDone = Steps >= 2 + Floor;
		break;
	case 1: // Aimed burst
		if (StepTimer <= 0.f)
		{
			FireFan(1, 0.f, Floor >= 2);
			Steps++;
			StepTimer = 0.14f;
		}
		bDone = Steps >= 6;
		break;
	case 2: // Spiral
		if (StepTimer <= 0.f)
		{
			SpiralAngle += 17.f;
			const FVector Center = GetActorLocation() + FVector(0, 0, -30.f);
			for (int32 Arm = 0; Arm < 3; ++Arm)
			{
				const FVector D = FVector::ForwardVector.RotateAngleAxis(SpiralAngle + Arm * 120.f, FVector::UpVector);
				FireBullet(Center + D * 140.f, D);
			}
			StepTimer = 0.09f / Haste;
		}
		bDone = PatternTime >= 2.6f;
		break;
	case 3: // Wide fan
		if (StepTimer <= 0.f)
		{
			FireFan(7, 70.f, false);
			Steps++;
			StepTimer = 0.6f;
		}
		bDone = Steps >= 3;
		break;
	case 4: // Double ring, offset
		if (StepTimer <= 0.f)
		{
			FireRing(24, Steps * 7.5f);
			FireFan(3, 20.f, true);
			Steps++;
			StepTimer = 0.4f;
		}
		bDone = Steps >= 4;
		break;
	default:
		bDone = true;
		break;
	}

	if (bDone)
	{
		Pattern = -1;
		PatternDelay = FMath::FRandRange(1.0f, 1.6f) / Haste;
	}
}
