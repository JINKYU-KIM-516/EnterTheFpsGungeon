#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FGProjectile.generated.h"

class UStaticMeshComponent;

/** A bullet. Player bullets are small, fast and yellow; enemy bullets are big, slow and red. Rockets explode. */
UCLASS()
class AFGProjectile : public AActor
{
	GENERATED_BODY()

public:
	AFGProjectile();

	static AFGProjectile* Fire(UWorld* World, AActor* Shooter, bool bEnemy, const FVector& From, const FVector& Velocity,
		float Radius, float Damage, float BossMultiplier = 1.f);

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
};
