#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FGEffect.generated.h"

class UStaticMeshComponent;

/** A short-lived sphere that grows then shrinks away. Used for smoke, sparks and explosions. */
UCLASS()
class AFGEffect : public AActor
{
	GENERATED_BODY()

public:
	AFGEffect();

	static AFGEffect* Spawn(UWorld* World, const FVector& Location, const FLinearColor& Color,
		float StartSize, float EndSize, float Duration, const FVector& Velocity = FVector::ZeroVector);

	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Mesh;

	float StartSize = 10.f;
	float EndSize = 40.f;
	float Duration = 0.4f;
	float Age = 0.f;
	FVector Velocity = FVector::ZeroVector;
};
