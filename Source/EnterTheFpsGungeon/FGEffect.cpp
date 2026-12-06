#include "FGEffect.h"
#include "FGFx.h"

#include "FGTypes.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"

AFGEffect::AFGEffect()
{
	PrimaryActorTick.bCanEverTick = true;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	Mesh->SetCastShadow(false);
	Mesh->SetGenerateOverlapEvents(false);
}

AFGEffect* AFGEffect::Spawn(UWorld* World, const FVector& Location, const FLinearColor& Color,
	float InStartSize, float InEndSize, float InDuration, const FVector& InVelocity)
{
	// Effects are now soft particles (glow or smoke) drawn by the FX manager instead of solid spheres.
	FGFx::Puff(World, Location, Color, InStartSize, InEndSize, FMath::Max(0.05f, InDuration), InVelocity);
	return nullptr;
}

void AFGEffect::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float A = FMath::Clamp(Age / Duration, 0.f, 1.f);
	float Size = FMath::Lerp(StartSize, EndSize, FMath::Sqrt(A));
	if (A > 0.65f)
	{
		Size *= (1.f - A) / 0.35f;
	}
	Mesh->SetWorldScale3D(FVector(FMath::Max(Size, 0.1f) / 100.f));
	if (!Velocity.IsNearlyZero())
	{
		AddActorWorldOffset(Velocity * DeltaSeconds);
	}
	if (Age >= Duration)
	{
		Destroy();
	}
}
