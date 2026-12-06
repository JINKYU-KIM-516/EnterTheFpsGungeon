#include "FGFx.h"

#include "FGTypes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

namespace FGFx
{
	UMaterialInterface* GlowMaterial() { return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/M_FX_Glow.M_FX_Glow")); }
	UMaterialInterface* SmokeMaterial() { return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/M_FX_Smoke.M_FX_Smoke")); }
}

namespace
{
	UInstancedStaticMeshComponent* MakeLayer(AActor* Owner, const TCHAR* Name, UMaterialInterface* Mat)
	{
		UInstancedStaticMeshComponent* C = Owner->CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		C->SetCastShadow(false);
		C->SetGenerateOverlapEvents(false);
		C->NumCustomDataFloats = 4;
		C->bAffectDistanceFieldLighting = false;
		C->SetCanEverAffectNavigation(false);
		if (Mat)
		{
			C->SetMaterial(0, Mat);
		}
		return C;
	}

	float Rand(float A, float B) { return FMath::FRandRange(A, B); }
}

AFGFxManager::AFGFxManager()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Movable);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> GlowMat(TEXT("/Game/FX/M_FX_Glow.M_FX_Glow"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SmokeMat(TEXT("/Game/FX/M_FX_Smoke.M_FX_Smoke"));

	GlowMesh = MakeLayer(this, TEXT("Glow"), GlowMat.Object);
	SmokeMesh = MakeLayer(this, TEXT("Smoke"), SmokeMat.Object);
	GlowMesh->SetupAttachment(RootComponent);
	SmokeMesh->SetupAttachment(RootComponent);
	GlowMesh->SetStaticMesh(Sphere.Object);
	SmokeMesh->SetStaticMesh(Sphere.Object);
	// Bounds are huge so the batches are never culled while particles are spread over the floor.
	GlowMesh->SetBoundsScale(1000.f);
	SmokeMesh->SetBoundsScale(1000.f);
}

AFGFxManager* AFGFxManager::Get(UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<AFGFxManager> It(World); It; ++It)
	{
		return *It;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<AFGFxManager>(AFGFxManager::StaticClass(), FTransform::Identity, Params);
}

void AFGFxManager::Emit(const FFGParticle& P)
{
	TArray<FFGParticle>& List = P.Layer == EFGFxLayer::Glow ? Glow : Smoke;
	if (List.Num() < 3000)
	{
		List.Add(P);
	}
}

void AFGFxManager::AddTorch(const FVector& FlameBase)
{
	Torches.Add({ FlameBase, Rand(0.f, 0.05f), Rand(0.f, 100.f) });
}

void AFGFxManager::ClearTorches()
{
	Torches.Reset();
}

void AFGFxManager::AddFlashLight(const FVector& Location, const FLinearColor& Color, float Intensity, float Radius, float Duration)
{
	UPointLightComponent* L = NewObject<UPointLightComponent>(this);
	L->SetMobility(EComponentMobility::Movable);
	L->SetupAttachment(RootComponent);
	L->SetWorldLocation(Location);
	L->SetIntensityUnits(ELightUnits::Candelas);
	L->SetIntensity(Intensity);
	L->SetAttenuationRadius(Radius);
	L->SetLightColor(Color);
	L->SetCastShadows(false);
	L->RegisterComponent();
	Flashes.Add({ L, 0.f, Duration, Intensity });
}

void AFGFxManager::EmitTorches(float DeltaSeconds)
{
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Player)
	{
		return;
	}
	const FVector Eye = Player->GetActorLocation();
	for (FTorch& T : Torches)
	{
		// Only torches near the player burn visibly; far ones are behind walls anyway.
		if (FVector::DistSquared(T.Pos, Eye) > FMath::Square(3200.f))
		{
			continue;
		}
		T.Timer -= DeltaSeconds;
		while (T.Timer <= 0.f)
		{
			T.Timer += 0.035f;
			const float Flicker = 0.75f + 0.25f * FMath::Sin(Clock * 17.f + T.Seed) * FMath::Sin(Clock * 7.3f + T.Seed * 2.f);
			FFGParticle F;
			F.Layer = EFGFxLayer::Glow;
			F.Pos = T.Pos + FVector(Rand(-4.f, 4.f), Rand(-4.f, 4.f), Rand(0.f, 4.f));
			F.Vel = FVector(Rand(-14.f, 14.f), Rand(-14.f, 14.f), Rand(90.f, 150.f));
			F.Life = Rand(0.3f, 0.5f);
			F.Size0 = Rand(26.f, 36.f) * Flicker;
			F.Size1 = 6.f;
			F.C0 = FLinearColor(1.f, 0.42f, 0.08f, 9.f * Flicker);
			F.C1 = FLinearColor(0.9f, 0.08f, 0.01f, 0.f);
			F.Drag = 1.5f;
			F.Gravity = 60.f;
			Emit(F);

			// Hot core that stays put.
			if (FMath::FRand() < 0.6f)
			{
				FFGParticle Core = F;
				Core.Pos = T.Pos + FVector(0, 0, 4.f);
				Core.Vel = FVector(0, 0, 20.f);
				Core.Life = 0.12f;
				Core.Size0 = 30.f;
				Core.Size1 = 22.f;
				Core.C0 = FLinearColor(1.f, 0.65f, 0.25f, 7.f);
				Core.C1 = FLinearColor(1.f, 0.4f, 0.1f, 0.f);
				Emit(Core);
			}
			// Thin smoke above the flame.
			if (FMath::FRand() < 0.12f)
			{
				FFGParticle S;
				S.Layer = EFGFxLayer::Smoke;
				S.Pos = T.Pos + FVector(0, 0, 28.f);
				S.Vel = FVector(Rand(-8.f, 8.f), Rand(-8.f, 8.f), Rand(50.f, 80.f));
				S.Life = Rand(1.f, 1.6f);
				S.Size0 = 10.f;
				S.Size1 = 40.f;
				S.C0 = FLinearColor(0.08f, 0.07f, 0.06f, 0.22f);
				S.C1 = FLinearColor(0.12f, 0.12f, 0.12f, 0.f);
				S.Drag = 0.5f;
				Emit(S);
			}
		}
	}
}

void AFGFxManager::Simulate(float DeltaSeconds)
{
	auto Step = [DeltaSeconds](TArray<FFGParticle>& List)
	{
		for (int32 i = List.Num() - 1; i >= 0; --i)
		{
			FFGParticle& P = List[i];
			P.Age += DeltaSeconds;
			if (P.Age >= P.Life)
			{
				List.RemoveAtSwap(i, EAllowShrinking::No);
				continue;
			}
			P.Vel *= FMath::Max(0.f, 1.f - P.Drag * DeltaSeconds);
			P.Vel.Z += P.Gravity * DeltaSeconds;
			P.Pos += P.Vel * DeltaSeconds;
		}
	};
	Step(Glow);
	Step(Smoke);
}

void AFGFxManager::Upload(UInstancedStaticMeshComponent* Mesh, const TArray<FFGParticle>& List)
{
	const int32 Want = List.Num();
	const int32 Have = Mesh->GetInstanceCount();
	if (Have < Want)
	{
		TArray<FTransform> Extra;
		Extra.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.01f)), Want - Have);
		Mesh->AddInstances(Extra, false, true, false);
	}
	else if (Have > Want)
	{
		TArray<int32> Remove;
		for (int32 i = Have - 1; i >= Want; --i) Remove.Add(i);
		Mesh->RemoveInstances(Remove, true);
	}
	if (Want == 0)
	{
		return;
	}

	TArray<FTransform> Xforms;
	TArray<float> Data;
	Xforms.Reserve(Want);
	Data.Reserve(Want * 4);
	for (const FFGParticle& P : List)
	{
		const float T = FMath::Clamp(P.Age / P.Life, 0.f, 1.f);
		const float Size = FMath::Lerp(P.Size0, P.Size1, FMath::Sqrt(T));
		FLinearColor C = FMath::Lerp(P.C0, P.C1, T);
		if (P.Layer == EFGFxLayer::Smoke)
		{
			C.A *= FMath::Clamp(T / 0.12f, 0.f, 1.f); // fade in so puffs don't pop
		}
		Xforms.Add(FTransform(FQuat::Identity, P.Pos, FVector(FMath::Max(Size, 0.5f) / 100.f)));
		Data.Add(C.R);
		Data.Add(C.G);
		Data.Add(C.B);
		Data.Add(C.A);
	}
	Mesh->BatchUpdateInstancesTransforms(0, Xforms, true, false, true);
	Mesh->SetCustomData(0, Want - 1, Data, false);
	Mesh->MarkRenderStateDirty();
}

void AFGFxManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	EmitTorches(DeltaSeconds);
	Simulate(DeltaSeconds);
	Upload(GlowMesh, Glow);
	Upload(SmokeMesh, Smoke);

	for (int32 i = Flashes.Num() - 1; i >= 0; --i)
	{
		FFlash& F = Flashes[i];
		F.Age += DeltaSeconds;
		UPointLightComponent* L = F.Light.Get();
		if (!L || F.Age >= F.Life)
		{
			if (L) L->DestroyComponent();
			Flashes.RemoveAtSwap(i);
			continue;
		}
		L->SetIntensity(F.Peak * FMath::Square(1.f - F.Age / F.Life));
	}
}

// ---------------------------------------------------------------------------
// Ready-made effects
// ---------------------------------------------------------------------------

namespace FGFx
{
	void Explosion(UWorld* World, const FVector& At, float Radius)
	{
		AFGFxManager* M = AFGFxManager::Get(World);
		if (!M)
		{
			return;
		}
		// Bright flash
		{
			FFGParticle P;
			P.Pos = At;
			P.Life = 0.2f;
			P.Size0 = Radius * 1.1f;
			P.Size1 = Radius * 1.7f;
			P.C0 = FLinearColor(1.f, 0.9f, 0.7f, 24.f);
			P.C1 = FLinearColor(1.f, 0.5f, 0.1f, 0.f);
			M->Emit(P);
		}
		// Fireballs rolling outward and up
		for (int32 i = 0; i < 22; ++i)
		{
			FFGParticle P;
			const FVector Dir = (FMath::VRand() + FVector(0, 0, 0.4f)).GetSafeNormal();
			P.Pos = At + Dir * Rand(0.f, Radius * 0.2f);
			P.Vel = Dir * Rand(Radius * 1.2f, Radius * 2.6f);
			P.Life = Rand(0.5f, 0.9f);
			P.Size0 = Rand(Radius * 0.45f, Radius * 0.7f);
			P.Size1 = Rand(Radius * 0.15f, Radius * 0.3f);
			P.C0 = FLinearColor(1.f, Rand(0.55f, 0.8f), 0.2f, Rand(12.f, 18.f));
			P.C1 = FLinearColor(0.8f, 0.12f, 0.02f, 0.f);
			P.Drag = 5.f;
			P.Gravity = 160.f;
			M->Emit(P);
		}
		// Thick smoke that lingers and rises
		for (int32 i = 0; i < 16; ++i)
		{
			FFGParticle P;
			P.Layer = EFGFxLayer::Smoke;
			const FVector Dir = (FMath::VRand() + FVector(0, 0, 0.5f)).GetSafeNormal();
			P.Pos = At + Dir * Rand(0.f, Radius * 0.3f);
			P.Vel = Dir * Rand(Radius * 0.6f, Radius * 1.4f);
			P.Life = Rand(1.4f, 2.4f);
			P.Size0 = Rand(Radius * 0.3f, Radius * 0.5f);
			P.Size1 = Rand(Radius * 0.9f, Radius * 1.3f);
			const float G = Rand(0.05f, 0.1f);
			P.C0 = FLinearColor(G, G * 0.9f, G * 0.8f, 0.55f);
			P.C1 = FLinearColor(0.16f, 0.16f, 0.16f, 0.f);
			P.Drag = 2.5f;
			P.Gravity = 90.f;
			M->Emit(P);
		}
		// Sparks
		for (int32 i = 0; i < 26; ++i)
		{
			FFGParticle P;
			const FVector Dir = (FMath::VRand() + FVector(0, 0, 0.6f)).GetSafeNormal();
			P.Pos = At;
			P.Vel = Dir * Rand(700.f, 1500.f);
			P.Life = Rand(0.4f, 0.9f);
			P.Size0 = Rand(5.f, 8.f);
			P.Size1 = 1.5f;
			P.C0 = FLinearColor(1.f, 0.8f, 0.4f, 10.f);
			P.C1 = FLinearColor(1.f, 0.3f, 0.05f, 0.f);
			P.Drag = 1.2f;
			P.Gravity = -1100.f;
			M->Emit(P);
		}
		M->AddFlashLight(At + FVector(0, 0, 40.f), FLinearColor(1.f, 0.6f, 0.25f), 25000.f, Radius * 4.f, 0.45f);
	}

	void MuzzleFlash(UWorld* World, const FVector& At, const FVector& Dir, float Scale)
	{
		AFGFxManager* M = AFGFxManager::Get(World);
		if (!M)
		{
			return;
		}
		for (int32 i = 0; i < 3; ++i)
		{
			FFGParticle P;
			P.Pos = At + Dir * (i * 4.f * Scale);
			P.Vel = Dir * 300.f * Scale;
			P.Life = 0.05f;
			P.Size0 = (12.f - i * 3.f) * Scale;
			P.Size1 = (18.f - i * 4.f) * Scale;
			P.C0 = FLinearColor(1.f, 0.85f, 0.45f, 10.f);
			P.C1 = FLinearColor(1.f, 0.45f, 0.1f, 0.f);
			M->Emit(P);
		}
		FFGParticle S;
		S.Layer = EFGFxLayer::Smoke;
		S.Pos = At + Dir * 6.f;
		S.Vel = Dir * 60.f + FVector(0, 0, 30.f);
		S.Life = 0.5f;
		S.Size0 = 4.f * Scale;
		S.Size1 = 18.f * Scale;
		S.C0 = FLinearColor(0.3f, 0.3f, 0.3f, 0.35f);
		S.C1 = FLinearColor(0.4f, 0.4f, 0.4f, 0.f);
		S.Drag = 2.f;
		M->Emit(S);
	}

	void Impact(UWorld* World, const FVector& At, const FLinearColor& Color, float Scale)
	{
		AFGFxManager* M = AFGFxManager::Get(World);
		if (!M)
		{
			return;
		}
		FFGParticle Flash;
		Flash.Pos = At;
		Flash.Life = 0.08f;
		Flash.Size0 = 10.f * Scale;
		Flash.Size1 = 22.f * Scale;
		Flash.C0 = FLinearColor(Color.R, Color.G, Color.B, 8.f);
		Flash.C1 = FLinearColor(Color.R, Color.G * 0.5f, Color.B * 0.3f, 0.f);
		M->Emit(Flash);
		for (int32 i = 0; i < 5; ++i)
		{
			FFGParticle P;
			P.Pos = At;
			P.Vel = FMath::VRand() * Rand(250.f, 600.f);
			P.Life = Rand(0.15f, 0.35f);
			P.Size0 = 3.f * Scale;
			P.Size1 = 1.f;
			P.C0 = FLinearColor(Color.R, Color.G, Color.B, 9.f);
			P.C1 = FLinearColor(Color.R, Color.G * 0.4f, 0.f, 0.f);
			P.Gravity = -900.f;
			M->Emit(P);
		}
		FFGParticle S;
		S.Layer = EFGFxLayer::Smoke;
		S.Pos = At;
		S.Vel = FVector(0, 0, 40.f);
		S.Life = 0.6f;
		S.Size0 = 6.f * Scale;
		S.Size1 = 26.f * Scale;
		S.C0 = FLinearColor(0.35f, 0.33f, 0.3f, 0.3f);
		S.C1 = FLinearColor(0.4f, 0.4f, 0.4f, 0.f);
		S.Drag = 2.f;
		M->Emit(S);
	}

	void SmokePuff(UWorld* World, const FVector& At, float Size, const FVector& Vel, float Darkness, float Life)
	{
		AFGFxManager* M = AFGFxManager::Get(World);
		if (!M)
		{
			return;
		}
		FFGParticle S;
		S.Layer = EFGFxLayer::Smoke;
		S.Pos = At;
		S.Vel = Vel;
		S.Life = Life * Rand(0.8f, 1.2f);
		S.Size0 = Size * 0.4f;
		S.Size1 = Size * Rand(1.f, 1.4f);
		const float G = FMath::Lerp(0.5f, 0.06f, Darkness);
		S.C0 = FLinearColor(G, G, G, 0.55f);
		S.C1 = FLinearColor(G + 0.1f, G + 0.1f, G + 0.1f, 0.f);
		S.Drag = 2.f;
		S.Gravity = 40.f;
		M->Emit(S);
	}

	void Summon(UWorld* World, const FVector& Feet, float Height)
	{
		AFGFxManager* M = AFGFxManager::Get(World);
		if (!M)
		{
			return;
		}
		// A column of violet sparks spiralling up from the floor, plus a dark cloud hiding the body.
		for (int32 i = 0; i < 24; ++i)
		{
			FFGParticle P;
			const float A = Rand(0.f, 2.f * PI);
			const float R = Rand(20.f, 55.f);
			P.Pos = Feet + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, Rand(0.f, 20.f));
			P.Vel = FVector(-FMath::Sin(A) * 120.f, FMath::Cos(A) * 120.f, Rand(120.f, 300.f));
			P.Life = Rand(0.4f, 0.7f);
			P.Size0 = Rand(8.f, 14.f);
			P.Size1 = 2.f;
			P.C0 = FLinearColor(0.75f, 0.3f, 1.f, 8.f);
			P.C1 = FLinearColor(0.3f, 0.05f, 0.6f, 0.f);
			P.Drag = 1.f;
			M->Emit(P);
		}
		for (int32 i = 0; i < 8; ++i)
		{
			FFGParticle S;
			S.Layer = EFGFxLayer::Smoke;
			S.Pos = Feet + FVector(Rand(-30.f, 30.f), Rand(-30.f, 30.f), Rand(0.f, Height));
			S.Vel = FVector(Rand(-40.f, 40.f), Rand(-40.f, 40.f), Rand(20.f, 60.f));
			S.Life = Rand(0.6f, 0.9f);
			S.Size0 = Height * 0.9f;
			S.Size1 = Height * 1.3f;
			S.C0 = FLinearColor(0.12f, 0.03f, 0.18f, 0.85f);
			S.C1 = FLinearColor(0.2f, 0.1f, 0.25f, 0.f);
			S.Drag = 2.f;
			M->Emit(S);
		}
		{
			FFGParticle Glow;
			Glow.Pos = Feet + FVector(0, 0, Height * 0.4f);
			Glow.Life = 0.45f;
			Glow.Size0 = Height * 1.6f;
			Glow.Size1 = Height * 2.2f;
			Glow.C0 = FLinearColor(0.6f, 0.2f, 1.f, 3.f);
			Glow.C1 = FLinearColor(0.3f, 0.05f, 0.6f, 0.f);
			M->Emit(Glow);
		}
	}

	void Puff(UWorld* World, const FVector& At, const FLinearColor& Color, float StartSize, float EndSize, float Duration, const FVector& Vel)
	{
		AFGFxManager* M = AFGFxManager::Get(World);
		if (!M)
		{
			return;
		}
		const float Sat = FMath::Max3(Color.R, Color.G, Color.B) - FMath::Min3(Color.R, Color.G, Color.B);
		FFGParticle P;
		P.Pos = At;
		P.Vel = Vel;
		P.Life = Duration;
		P.Size0 = StartSize;
		P.Size1 = EndSize;
		if (Sat < 0.12f)
		{
			P.Layer = EFGFxLayer::Smoke;
			P.C0 = FLinearColor(Color.R, Color.G, Color.B, 0.5f);
			P.C1 = FLinearColor(Color.R, Color.G, Color.B, 0.f);
			P.Drag = 1.5f;
			P.Gravity = 30.f;
		}
		else
		{
			P.C0 = FLinearColor(Color.R, Color.G, Color.B, 5.f);
			P.C1 = FLinearColor(Color.R, Color.G * 0.5f, Color.B * 0.5f, 0.f);
		}
		M->Emit(P);
	}
}
