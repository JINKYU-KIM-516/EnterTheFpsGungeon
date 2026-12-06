#include "FGProjectilePool.h"

#include "FGProjectile.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"

namespace
{
	int32 GPoolEnabled = 1;
	FAutoConsoleVariableRef CVarPoolEnabled(TEXT("fg.ProjectilePool"), GPoolEnabled,
		TEXT("1 = recycle bullets through UFGProjectilePool (default), 0 = SpawnActor/Destroy every bullet."));

	// Enough for a boss ring pattern plus the player's fire without growing during the fight.
	constexpr int32 PrewarmCount = 192;

	/** Adds the time spent in its scope to a counter. */
	struct FScopedSeconds
	{
		double& Total;
		double Start;
		explicit FScopedSeconds(double& InTotal) : Total(InTotal), Start(FPlatformTime::Seconds()) {}
		~FScopedSeconds() { Total += FPlatformTime::Seconds() - Start; }
	};
}

bool UFGProjectilePool::IsPoolingEnabled()
{
	return GPoolEnabled != 0;
}

UFGProjectilePool* UFGProjectilePool::Get(const UObject* WorldContext)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UFGProjectilePool>() : nullptr;
}

bool UFGProjectilePool::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UFGProjectilePool::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (IsPoolingEnabled())
	{
		Prewarm(PrewarmCount);
	}
}

void UFGProjectilePool::Prewarm(int32 Count)
{
	Free.Reserve(Free.Num() + Count);
	Active.Reserve(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		if (AFGProjectile* P = SpawnInactive())
		{
			Free.Add(P);
		}
	}
}

AFGProjectile* UFGProjectilePool::SpawnInactive()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AFGProjectile* P = World->SpawnActor<AFGProjectile>(AFGProjectile::StaticClass(), FTransform::Identity, Params);
	if (P)
	{
		Stats.Spawned++;
		Deactivate(P);
	}
	return P;
}

void UFGProjectilePool::Deactivate(AFGProjectile* P)
{
	P->SetActorHiddenInGame(true);
	P->SetActorTickEnabled(false);
	P->ActiveIndex = INDEX_NONE;
}

AFGProjectile* UFGProjectilePool::Acquire(const FVector& Location, const FRotator& Rotation)
{
	FScopedSeconds Timer(Stats.AcquireSeconds);

	AFGProjectile* P = nullptr;
	// Something outside the pool may have destroyed a parked bullet (world teardown); skip those.
	while (!P && Free.Num() > 0)
	{
		AFGProjectile* Candidate = Free.Pop(EAllowShrinking::No);
		if (IsValid(Candidate))
		{
			P = Candidate;
			Stats.Reused++;
		}
	}
	if (!P)
	{
		P = SpawnInactive();
		if (!P)
		{
			return nullptr;
		}
	}

	// Clean slate: no data from the bullet's previous life (shooter, hit list, rocket, pierce...) may leak.
	P->ResetState();
	P->SetActorLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::ResetPhysics);
	P->SetActorHiddenInGame(false);
	P->SetActorTickEnabled(true);

	P->ActiveIndex = Active.Add(P);
	Stats.Fired++;
	Stats.PeakActive = FMath::Max(Stats.PeakActive, Active.Num());
	return P;
}

void UFGProjectilePool::Release(AFGProjectile* P)
{
	if (!P || P->ActiveIndex == INDEX_NONE)
	{
		return; // not in flight (already returned)
	}
	FScopedSeconds Timer(Stats.ReleaseSeconds);
	Stats.Released++;

	// O(1) removal: move the last flying bullet into this slot.
	const int32 Index = P->ActiveIndex;
	check(Active.IsValidIndex(Index) && Active[Index] == P);
	Active.RemoveAtSwap(Index, EAllowShrinking::No);
	if (Active.IsValidIndex(Index))
	{
		Active[Index]->ActiveIndex = Index;
	}

	if (IsPoolingEnabled())
	{
		Deactivate(P);
		P->Shooter.Reset(); // don't keep pointing at dead enemies while parked
		Free.Add(P);
	}
	else
	{
		P->ActiveIndex = INDEX_NONE;
		P->Destroy();
		Stats.Destroyed++;
	}
}

int32 UFGProjectilePool::ReleaseAll(TFunctionRef<bool(AFGProjectile*)> Filter)
{
	int32 Count = 0;
	// Backwards: Release() swaps the last element into the freed slot, which we have already visited.
	for (int32 i = Active.Num() - 1; i >= 0; --i)
	{
		if (i < Active.Num() && Filter(Active[i]))
		{
			Release(Active[i]);
			Count++;
		}
	}
	return Count;
}

int32 UFGProjectilePool::ReleaseAll()
{
	return ReleaseAll([](AFGProjectile*) { return true; });
}

FString UFGProjectilePool::DescribeStats() const
{
	const double AcquireUs = Stats.Fired > 0 ? Stats.AcquireSeconds * 1e6 / Stats.Fired : 0.0;
	const double ReleaseUs = Stats.Released > 0 ? Stats.ReleaseSeconds * 1e6 / Stats.Released : 0.0;
	return FString::Printf(TEXT("pool=%s fired=%d spawned=%d reused=%d destroyed=%d peakActive=%d active=%d free=%d acquire=%.2fus release=%.2fus"),
		IsPoolingEnabled() ? TEXT("on") : TEXT("off"), Stats.Fired, Stats.Spawned, Stats.Reused, Stats.Destroyed, Stats.PeakActive,
		Active.Num(), Free.Num(), AcquireUs, ReleaseUs);
}
