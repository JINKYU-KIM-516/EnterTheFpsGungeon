#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FGProjectile.generated.h"

class UStaticMeshComponent;
class UProceduralMeshComponent;

/**
 * A bullet. Player bullets are small, fast and yellow; enemy bullets are big, slow and red. Rockets explode.
 * Bullets are recycled by UFGProjectilePool: never Destroy() one, call ReturnToPool().
 */
UCLASS()
class AFGProjectile : public AActor
{
	GENERATED_BODY()

public:
	AFGProjectile();

	static AFGProjectile* Fire(UWorld* World, AActor* Shooter, bool bEnemy, const FVector& From, const FVector& Velocity,
		float Radius, float Damage, float BossMultiplier = 1.f);

	/** Ends this bullet's flight and gives it back to the pool. */
	void ReturnToPool();

	/** Back to a freshly constructed bullet. Called by the pool every time the bullet is taken out. */
	void ResetState();

	bool IsInFlight() const { return ActiveIndex != INDEX_NONE; }

	/** Slot in the pool's in-flight list, INDEX_NONE while parked in the pool. */
	int32 ActiveIndex = INDEX_NONE;

	/** Turns this into a rocket: rocket model, smoke trail, area damage on impact. */
	void MakeRocket(float InBlastRadius);

	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Mesh;

	bool bEnemy = false;
	FVector Velocity = FVector::ZeroVector;
	float Radius = 10.f;
	float Damage = 10.f;
	float BossMultiplier = 1.f;
	float Life = 6.f;

	/** How many more enemies this bullet may pass through. */
	int32 PierceLeft = 0;

	bool bRocket = false;
	float BlastRadius = 0.f;

	/** Set when this bullet touched the player while they were dodging. It can never hit them afterwards. */
	bool bPhased = false;

	TWeakObjectPtr<AActor> Shooter;

private:
	void Explode(const FVector& At);

	TArray<TWeakObjectPtr<AActor>> AlreadyHit;
	float TrailTimer = 0.f;

	/** Rocket body, built on first use and kept (hidden) for the next time this bullet becomes a rocket. */
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> RocketModel;
};
