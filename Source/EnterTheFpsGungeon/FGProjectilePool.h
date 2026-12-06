#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "FGProjectilePool.generated.h"

class AFGProjectile;

/**
 * Object pool for every bullet in the game (player, enemy and boss).
 *
 * Bullets are spawned once (Prewarm) and then recycled: Acquire() takes a hidden, non-ticking bullet out of the
 * free list, Release() hides it and puts it back. Nothing is spawned or destroyed while fighting, so a boss pattern
 * of hundreds of bullets costs no SpawnActor/Destroy calls and leaves no garbage for the GC.
 *
 * The pool lives as long as the world, so floor changes and run restarts only release bullets back into it.
 * Console variable fg.ProjectilePool 0 turns pooling off (spawn/destroy every bullet) for comparison.
 */
UCLASS()
class UFGProjectilePool : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UFGProjectilePool* Get(const UObject* WorldContext);

	/** Takes a bullet out of the pool (or spawns one if the pool is empty) and places it, visible and ticking. */
	AFGProjectile* Acquire(const FVector& Location, const FRotator& Rotation);

	/** Hides the bullet, stops its tick and returns it to the pool. Safe to call twice. */
	void Release(AFGProjectile* Projectile);

	/** Returns every flying bullet that passes Filter (all of them when none is given). Returns how many. */
	int32 ReleaseAll(TFunctionRef<bool(AFGProjectile*)> Filter);
	int32 ReleaseAll();

	/** Bullets currently in flight. Do not release while iterating this; use ReleaseAll(Filter). */
	const TArray<TObjectPtr<AFGProjectile>>& GetActive() const { return Active; }

	void Prewarm(int32 Count);

	// Statistics, for the debug console ("pool") and the auto test.
	struct FStats
	{
		int32 Fired = 0;      // Acquire calls
		int32 Spawned = 0;    // SpawnActor calls (prewarm included)
		int32 Reused = 0;     // Acquire calls served from the free list
		int32 Destroyed = 0;  // Destroy calls (only when pooling is off)
		int32 PeakActive = 0;
		double AcquireSeconds = 0.0;
		double ReleaseSeconds = 0.0;
		int32 Released = 0;
	};
	const FStats& GetStats() const { return Stats; }
	int32 NumFree() const { return Free.Num(); }
	FString DescribeStats() const;

	static bool IsPoolingEnabled();

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	AFGProjectile* SpawnInactive();
	void Deactivate(AFGProjectile* P);

	UPROPERTY()
	TArray<TObjectPtr<AFGProjectile>> Free;

	UPROPERTY()
	TArray<TObjectPtr<AFGProjectile>> Active;

	FStats Stats;
};
