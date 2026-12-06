#include "FGProjectile.h"

#include "FGCharacter.h"
#include "FGEffect.h"
#include "FGFx.h"
#include "FGEnemy.h"
#include "FGModels.h"
#include "FGProjectilePool.h"
#include "ProceduralMeshComponent.h"
#include "FGSound.h"
#include "FGTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"

AFGProjectile::AFGProjectile()
{
	PrimaryActorTick.bCanEverTick = true;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	Mesh->SetCastShadow(false);
	Mesh->SetGenerateOverlapEvents(false);
}

AFGProjectile* AFGProjectile::Fire(UWorld* World, AActor* InShooter, bool bInEnemy, const FVector& From, const FVector& InVelocity,
	float InRadius, float InDamage, float InBossMultiplier)
{
	UFGProjectilePool* Pool = UFGProjectilePool::Get(World);
	if (!Pool)
	{
		return nullptr;
	}
	// Recycled from the pool instead of SpawnActor; the pool has already reset every field.
	AFGProjectile* P = Pool->Acquire(From, InVelocity.Rotation());
	if (P)
	{
		P->Shooter = InShooter;
		P->bEnemy = bInEnemy;
		P->Velocity = InVelocity;
		P->Radius = InRadius;
		P->Damage = InDamage;
		P->BossMultiplier = InBossMultiplier;
		P->Mesh->SetMaterial(0, FG::ColorMat(bInEnemy ? FG::EnemyBulletColor : FG::PlayerBulletColor));
		P->Mesh->SetWorldScale3D(FVector(InRadius * 2.f / 100.f));
	}
	return P;
}

void AFGProjectile::ResetState()
{
	bEnemy = false;
	Velocity = FVector::ZeroVector;
	Radius = 10.f;
	Damage = 10.f;
	BossMultiplier = 1.f;
	Life = 6.f;
	PierceLeft = 0;
	bRocket = false;
	BlastRadius = 0.f;
	bPhased = false;
	Shooter.Reset();
	AlreadyHit.Reset();
	TrailTimer = 0.f;

	if (Mesh->GetStaticMesh() != FG::SphereMesh())
	{
		Mesh->SetStaticMesh(FG::SphereMesh());
	}
	Mesh->SetVisibility(true);
	if (RocketModel)
	{
		RocketModel->SetVisibility(false);
	}
}

void AFGProjectile::ReturnToPool()
{
	if (UFGProjectilePool* Pool = UFGProjectilePool::Get(this))
	{
		Pool->Release(this);
	}
	else
	{
		Destroy();
	}
}

void AFGProjectile::MakeRocket(float InBlastRadius)
{
	bRocket = true;
	BlastRadius = InBlastRadius;
	Mesh->SetWorldScale3D(FVector(1.f));
	Mesh->SetVisibility(false);
	if (RocketModel)
	{
		RocketModel->SetVisibility(true); // reused from an earlier life as a rocket
	}
	else
	{
		RocketModel = FGModels::Rocket(this, Mesh, 48.f);
	}
}

void AFGProjectile::Explode(const FVector& At)
{
	UWorld* World = GetWorld();
	FGSound::Play(this, EFGSound::Explosion, 0.9f, &At);
	FGFx::Explosion(World, At, BlastRadius);
	TArray<AFGEnemyBase*> Victims;
	for (TActorIterator<AFGEnemyBase> It(World); It; ++It)
	{
		if (!It->bDead && FVector::Dist(It->GetActorLocation(), At) < BlastRadius + It->GetCapsuleComponent()->GetScaledCapsuleRadius())
		{
			Victims.Add(*It);
		}
	}
	for (AFGEnemyBase* E : Victims)
	{
		if (IsValid(E))
		{
			E->TakeHit(E->IsBoss() ? Damage * BossMultiplier : Damage);
		}
	}
	ReturnToPool();
}

void AFGProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Life -= DeltaSeconds;
	if (Life <= 0.f)
	{
		if (bRocket)
		{
			Explode(GetActorLocation());
		}
		else
		{
			ReturnToPool();
		}
		return;
	}

	UWorld* World = GetWorld();
	const FVector Start = GetActorLocation();
	const FVector End = Start + Velocity * DeltaSeconds;
	AFGCharacter* Player = Cast<AFGCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));

	if (bRocket && Life < 5.85f) // no smoke right in front of the shooter's face
	{
		TrailTimer -= DeltaSeconds;
		if (TrailTimer <= 0.f)
		{
			TrailTimer = 0.025f;
			AFGEffect::Spawn(World, Start - Velocity.GetSafeNormal() * 30.f, FLinearColor(0.55f, 0.55f, 0.55f), 8.f, 26.f, 0.4f,
				FMath::VRand() * 20.f);
		}
	}

	FCollisionQueryParams Query(SCENE_QUERY_STAT(FGProjectile), false, this);
	if (Shooter.IsValid())
	{
		Query.AddIgnoredActor(Shooter.Get());
	}
	for (const TWeakObjectPtr<AActor>& A : AlreadyHit)
	{
		if (A.IsValid()) Query.AddIgnoredActor(A.Get());
	}
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	if (!bEnemy)
	{
		Objects.AddObjectTypesToQuery(ECC_Pawn);
		if (Player)
		{
			Query.AddIgnoredActor(Player);
		}
	}

	FHitResult Hit;
	if (World->SweepSingleByObjectType(Hit, Start, End, FQuat::Identity, Objects, FCollisionShape::MakeSphere(Radius * 0.7f), Query))
	{
		if (bRocket)
		{
			Explode(Hit.Location);
			return;
		}
		if (!bEnemy)
		{
			if (AFGEnemyBase* Enemy = Cast<AFGEnemyBase>(Hit.GetActor()))
			{
				Enemy->TakeHit(Enemy->IsBoss() ? Damage * BossMultiplier : Damage);
				if (PierceLeft > 0)
				{
					// Sniper rounds go through and keep flying.
					PierceLeft--;
					AlreadyHit.Add(Enemy);
					FGFx::Impact(World, Hit.Location, FLinearColor(1.f, 0.8f, 0.4f), 1.f);
					SetActorLocation(End);
					return;
				}
			}
		}
		FGFx::Impact(World, Hit.Location, bEnemy ? FLinearColor(1.f, 0.3f, 0.1f) : FLinearColor(1.f, 0.8f, 0.4f), FMath::Max(1.f, Radius / 8.f));
		ReturnToPool();
		return;
	}

	SetActorLocation(End);

	if (bEnemy && Player && !Player->bDead)
	{
		const UCapsuleComponent* Cap = Player->GetCapsuleComponent();
		const float R = Cap->GetScaledCapsuleRadius();
		const float HalfH = Cap->GetScaledCapsuleHalfHeight();
		const FVector C = Player->GetActorLocation();
		const FVector A = C - FVector(0, 0, HalfH - R);
		const FVector B = C + FVector(0, 0, HalfH - R);
		const float Dist = FMath::PointDistToSegment(End, A, B);
		if (Dist < R + Radius)
		{
			if (Player->IsDodging())
			{
				bPhased = true;
			}
			else if (!bPhased)
			{
				Player->ReceiveHit();
				ReturnToPool();
				return;
			}
		}
	}
}
