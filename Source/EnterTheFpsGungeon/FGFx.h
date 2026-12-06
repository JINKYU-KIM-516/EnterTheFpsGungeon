#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FGFx.generated.h"

class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UMaterialInterface;

/** Which material a particle is drawn with. */
enum class EFGFxLayer : uint8
{
	Glow,  // additive: fire, sparks, flashes
	Smoke  // translucent: smoke, dust
};

struct FFGParticle
{
	EFGFxLayer Layer = EFGFxLayer::Glow;
	FVector Pos = FVector::ZeroVector;
	FVector Vel = FVector::ZeroVector;
	float Life = 0.5f;
	float Age = 0.f;
	float Size0 = 20.f;
	float Size1 = 40.f;
	/** RGB plus strength: brightness for Glow, opacity for Smoke. */
	FLinearColor C0 = FLinearColor::White;
	FLinearColor C1 = FLinearColor::Black;
	float Drag = 0.f;     // velocity damping per second
	float Gravity = 0.f;  // negative pulls down, positive makes it rise
};

/**
 * Lightweight particle system: every particle is one instance of a soft sphere in an
 * instanced mesh, so thousands cost a single draw call and the game ships no textures.
 */
UCLASS()
class AFGFxManager : public AActor
{
	GENERATED_BODY()

public:
	AFGFxManager();

	static AFGFxManager* Get(UWorld* World);

	virtual void Tick(float DeltaSeconds) override;

	void Emit(const FFGParticle& P);
	void AddTorch(const FVector& FlameBase);
	void ClearTorches();
	void AddFlashLight(const FVector& Location, const FLinearColor& Color, float Intensity, float Radius, float Duration);

	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> GlowMesh;

	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> SmokeMesh;

private:
	void Simulate(float DeltaSeconds);
	void Upload(UInstancedStaticMeshComponent* Mesh, const TArray<FFGParticle>& List);
	void EmitTorches(float DeltaSeconds);

	TArray<FFGParticle> Glow;
	TArray<FFGParticle> Smoke;

	struct FTorch { FVector Pos; float Timer; float Seed; };
	TArray<FTorch> Torches;

	struct FFlash { TWeakObjectPtr<UPointLightComponent> Light; float Age; float Life; float Peak; };
	TArray<FFlash> Flashes;

	float Clock = 0.f;
};

/** Ready-made effects. */
namespace FGFx
{
	void Explosion(UWorld* World, const FVector& At, float Radius);
	void MuzzleFlash(UWorld* World, const FVector& At, const FVector& Dir, float Scale = 1.f);
	void Impact(UWorld* World, const FVector& At, const FLinearColor& Color, float Scale = 1.f);
	void SmokePuff(UWorld* World, const FVector& At, float Size, const FVector& Vel, float Darkness = 0.5f, float Life = 1.f);
	void Summon(UWorld* World, const FVector& Feet, float Height);

	/** Generic soft puff; grey colours become smoke, coloured ones glow. */
	void Puff(UWorld* World, const FVector& At, const FLinearColor& Color, float StartSize, float EndSize, float Duration, const FVector& Vel);

	UMaterialInterface* GlowMaterial();
	UMaterialInterface* SmokeMaterial();
}
