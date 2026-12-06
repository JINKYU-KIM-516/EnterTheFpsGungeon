#include "FGRoom.h"

#include "FGCharacter.h"
#include "FGEffect.h"
#include "FGFx.h"
#include "FGEnemy.h"
#include "FGGameMode.h"
#include "FGItems.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/PawnMovementComponent.h"
#include "Kismet/GameplayStatics.h"

using namespace FGLayout;

namespace
{
	const FLinearColor WallColor(0.30f, 0.30f, 0.32f);
	const FLinearColor MortarColor(0.17f, 0.17f, 0.18f);
	const FLinearColor FloorColor(0.06f, 0.06f, 0.07f);
	const FLinearColor FloorSeamColor(0.03f, 0.03f, 0.035f);
	const FLinearColor CeilingColor(0.26f, 0.14f, 0.06f);
	const FLinearColor DoorColor(0.12f, 0.10f, 0.09f);

	// Shaft between the start room's ceiling and the scenery hole room above it.
	constexpr float StartShaftLen = 900.f;
	// How far the hole room's pit goes down. Deep enough that the room lights never reach the bottom.
	constexpr float PitDepth = 2400.f;
	// The player counts as having dropped once this far below the hole room's floor.
	constexpr float PitTriggerZ = -500.f;

	int32 Opposite(int32 Side) { return Side ^ 1; }

	UPointLightComponent* AddLight(AActor* Owner, const FVector& Loc, float Intensity, float Radius)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(Owner);
		L->SetMobility(EComponentMobility::Movable);
		L->SetupAttachment(Owner->GetRootComponent());
		L->SetRelativeLocation(Loc);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Intensity);
		L->SetAttenuationRadius(Radius);
		L->SetCastShadows(false);
		L->SetLightColor(FLinearColor(1.f, 0.88f, 0.72f));
		L->RegisterComponent();
		Owner->AddInstanceComponent(L);
		return L;
	}
}

// ---------------------------------------------------------------------------
// Room
// ---------------------------------------------------------------------------

AFGRoom::AFGRoom()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Movable);
}

FVector AFGRoom::SideDir(int32 Side)
{
	switch (Side)
	{
	case 0:  return FVector(1, 0, 0);
	case 1:  return FVector(-1, 0, 0);
	case 2:  return FVector(0, 1, 0);
	default: return FVector(0, -1, 0);
	}
}

int32 AFGRoom::SideFromDelta(const FIntPoint& D)
{
	if (D.X > 0) return 0;
	if (D.X < 0) return 1;
	if (D.Y > 0) return 2;
	return 3;
}

void AFGRoom::Build()
{
	BuildFloorAndCeiling();
	for (int32 Side = 0; Side < 4; ++Side)
	{
		BuildWall(Side);
		BuildTorches(Side);
	}
	BuildLights();
	BuildContents();
}

void AFGRoom::BuildFloorAndCeiling()
{
	const float OX = Half.X + WallT;
	const float OY = Half.Y + WallT;
	const float H = HoleSize * 0.5f;

	auto Slab = [&](float Z, const FLinearColor& Color, bool bHole)
	{
		if (!bHole)
		{
			FG::AddBox(this, nullptr, FVector(0, 0, Z), FVector(OX * 2.f, OY * 2.f, WallT), Color, true);
			return;
		}
		FG::AddBox(this, nullptr, FVector((H + OX) * 0.5f, 0, Z), FVector(OX - H, OY * 2.f, WallT), Color, true);
		FG::AddBox(this, nullptr, FVector(-(H + OX) * 0.5f, 0, Z), FVector(OX - H, OY * 2.f, WallT), Color, true);
		FG::AddBox(this, nullptr, FVector(0, (H + OY) * 0.5f, Z), FVector(H * 2.f, OY - H, WallT), Color, true);
		FG::AddBox(this, nullptr, FVector(0, -(H + OY) * 0.5f, Z), FVector(H * 2.f, OY - H, WallT), Color, true);
	};

	Slab(-WallT * 0.5f, FloorColor, Type == EFGRoomType::Hole);
	Slab(Height + WallT * 0.5f, CeilingColor, Type == EFGRoomType::Start);

	// Floor seams, so movement reads well on the dark floor.
	const float Step = 400.f;
	for (float X = -Half.X + Step; X < Half.X - 1.f; X += Step)
	{
		if (Type == EFGRoomType::Hole && FMath::Abs(X) < H + 5.f) continue;
		FG::AddBox(this, nullptr, FVector(X, 0, 0.5f), FVector(4.f, Half.Y * 2.f, 1.f), FloorSeamColor, false);
	}
	for (float Y = -Half.Y + Step; Y < Half.Y - 1.f; Y += Step)
	{
		if (Type == EFGRoomType::Hole && FMath::Abs(Y) < H + 5.f) continue;
		FG::AddBox(this, nullptr, FVector(0, Y, 0.6f), FVector(Half.X * 2.f, 4.f, 1.f), FloorSeamColor, false);
	}

	if (Type == EFGRoomType::Start)
	{
		// Cylindrical shaft in the ceiling. It opens into the hole of a scenery hole room above
		// (the floor the player just fell from). Players drop in from here.
		BuildShaft(Height + WallT, Height + WallT + StartShaftLen, false, false);
	}
	else if (Type == EFGRoomType::Hole && !bDecorative)
	{
		// Deep pit that fades to black, so its bottom is never seen.
		BuildShaft(-PitDepth, -WallT, false, true, true);
	}
}

void AFGRoom::BuildShaft(float Bottom, float Top, bool bCapTop, bool bCapBottom, bool bFadeDown)
{
	const float R = HoleSize * 0.5f * 1.45f;
	const int32 Segments = 16;
	const float Width = 2.f * PI * R / Segments * 1.2f;
	const FLinearColor C(0.22f, 0.22f, 0.24f);

	// A fading shaft is built in horizontal bands that get darker toward the bottom.
	const int32 Bands = bFadeDown ? FMath::Max(1, FMath::CeilToInt((Top - Bottom) / 200.f)) : 1;
	const float BandLen = (Top - Bottom) / Bands;
	for (int32 b = 0; b < Bands; ++b)
	{
		const float BandTop = Top - b * BandLen;
		const float T = Bands > 1 ? float(b) / (Bands - 1) : 0.f; // 0 at the top, 1 at the bottom
		// Quick falloff: about a quarter of the way down it is already nearly black.
		const float Bright = bFadeDown ? FMath::Clamp(1.f - T * 3.5f, 0.f, 1.f) : 1.f;
		const FLinearColor BandColor = C * (Bright * Bright);
		for (int32 i = 0; i < Segments; ++i)
		{
			const float Ang = 360.f * i / Segments;
			const FVector Dir = FVector::ForwardVector.RotateAngleAxis(Ang, FVector::UpVector);
			FG::AddBox(this, nullptr, Dir * (R + 20.f) + FVector(0, 0, BandTop - BandLen * 0.5f), FVector(40.f, Width, BandLen + 1.f), BandColor, true,
				FRotator(0.f, Ang, 0.f));
		}
	}
	if (bCapTop)
	{
		FG::AddMesh(this, nullptr, FG::CylinderMesh(), FVector(0, 0, Top + 20.f), FVector(2.f * R + 100.f, 2.f * R + 100.f, 40.f), C, true);
	}
	if (bCapBottom)
	{
		FG::AddMesh(this, nullptr, FG::CylinderMesh(), FVector(0, 0, Bottom - 20.f), FVector(2.f * R + 100.f, 2.f * R + 100.f, 40.f),
			bFadeDown ? FLinearColor::Black : FloorColor, true);
	}
}

void AFGRoom::BuildWall(int32 Side)
{
	const bool bXNormal = Side < 2;
	const FVector N = SideDir(Side);
	const FVector A = bXNormal ? FVector(0, 1, 0) : FVector(1, 0, 0);
	const float Offset = (bXNormal ? Half.X : Half.Y) + WallT * 0.5f;
	const float L = (bXNormal ? Half.Y : Half.X) * 2.f + WallT * 2.f;

	auto Piece = [&](float Along, float AlongSize, float ZCenter, float ZSize, const FLinearColor& Color, float Thick, bool bCollide) -> UStaticMeshComponent*
	{
		const FVector Loc = N * Offset + A * Along + FVector(0, 0, ZCenter);
		const FVector Size = bXNormal ? FVector(Thick, AlongSize, ZSize) : FVector(AlongSize, Thick, ZSize);
		return FG::AddBox(this, nullptr, Loc, Size, Color, bCollide);
	};

	if (!bDoor[Side])
	{
		Piece(0.f, L, Height * 0.5f, Height, WallColor, WallT, true);
	}
	else
	{
		const float SideLen = (L - DoorW) * 0.5f;
		const float SideCenter = DoorW * 0.5f + SideLen * 0.5f;
		Piece(SideCenter, SideLen, Height * 0.5f, Height, WallColor, WallT, true);
		Piece(-SideCenter, SideLen, Height * 0.5f, Height, WallColor, WallT, true);
		Piece(0.f, DoorW, (DoorH + Height) * 0.5f, Height - DoorH, WallColor, WallT, true);
		// Door frame trim
		Piece(DoorW * 0.5f + 10.f, 20.f, DoorH * 0.5f, DoorH, DoorColor, WallT + 10.f, false);
		Piece(-DoorW * 0.5f - 10.f, 20.f, DoorH * 0.5f, DoorH, DoorColor, WallT + 10.f, false);

		if (Type == EFGRoomType::Combat || Type == EFGRoomType::Boss)
		{
			// Door slab hidden in the wall above the opening; it slams down when combat starts.
			UStaticMeshComponent* Door = Piece(0.f, DoorW, DoorH * 1.5f + 2.f, DoorH, DoorColor, WallT * 0.6f, true);
			Doors.Add(Door);
		}
	}

	// Mortar lines give the walls a brick-course look.
	const float Inner = Offset - WallT * 0.5f - 1.f;
	for (float Z = 80.f; Z < Height - 10.f; Z += 80.f)
	{
		const bool bInDoorBand = bDoor[Side] && Z < DoorH + 5.f;
		const float InnerL = L - WallT * 2.f;
		if (!bInDoorBand)
		{
			const FVector Loc = N * Inner + FVector(0, 0, Z);
			FG::AddBox(this, nullptr, Loc, bXNormal ? FVector(2.f, InnerL, 4.f) : FVector(InnerL, 2.f, 4.f), MortarColor, false);
		}
		else
		{
			const float SideLen = (InnerL - DoorW) * 0.5f;
			const float SideCenter = DoorW * 0.5f + SideLen * 0.5f;
			for (float S : { SideCenter, -SideCenter })
			{
				const FVector Loc = N * Inner + A * S + FVector(0, 0, Z);
				FG::AddBox(this, nullptr, Loc, bXNormal ? FVector(2.f, SideLen, 4.f) : FVector(SideLen, 2.f, 4.f), MortarColor, false);
			}
		}
	}
}

void AFGRoom::BuildTorches(int32 Side)
{
	const bool bXNormal = Side < 2;
	const FVector N = SideDir(Side);
	const FVector A = bXNormal ? FVector(0, 1, 0) : FVector(1, 0, 0);
	const float Inner = (bXNormal ? Half.X : Half.Y) - 14.f;
	const float HalfLen = bXNormal ? Half.Y : Half.X;
	const float Z = FMath::Min(Height * 0.5f, 330.f);
	const float Spacing = 650.f;
	const int32 Count = FMath::Max(1, FMath::FloorToInt(HalfLen * 2.f / Spacing));
	for (int32 i = 0; i < Count; ++i)
	{
		const float Along = -HalfLen + (i + 0.5f) * (HalfLen * 2.f / Count);
		if (bDoor[Side] && FMath::Abs(Along) < DoorW * 0.5f + 110.f)
		{
			continue;
		}
		const FVector Base = N * Inner + A * Along + FVector(0, 0, Z);
		FG::AddBox(this, nullptr, Base + N * 8.f, FVector(14.f, 14.f, 14.f), FLinearColor(0.1f, 0.08f, 0.06f), false);
		FG::AddMesh(this, nullptr, FG::CylinderMesh(), Base - N * 4.f + FVector(0, 0, 10.f), FVector(10.f, 10.f, 46.f),
			FLinearColor(0.25f, 0.13f, 0.05f), false, FRotator(0.f, 0.f, 0.f));
		// Cup at the top of the stick; the flame itself is particles from the FX manager.
		FG::AddMesh(this, nullptr, FG::CylinderMesh(), Base - N * 4.f + FVector(0, 0, 33.f), FVector(16.f, 16.f, 6.f),
			FLinearColor(0.12f, 0.1f, 0.08f), false);
		if (AFGFxManager* Fx = AFGFxManager::Get(GetWorld()))
		{
			Fx->AddTorch(GetActorLocation() + Base - N * 4.f + FVector(0, 0, 36.f));
		}
	}
}

void AFGRoom::BuildLights()
{
	// No per-torch lights: the whole room is evenly bright.
	const float Spacing = 900.f;
	const int32 NX = FMath::Max(1, FMath::RoundToInt(Half.X * 2.f / Spacing));
	const int32 NY = FMath::Max(1, FMath::RoundToInt(Half.Y * 2.f / Spacing));
	for (int32 ix = 0; ix < NX; ++ix)
	{
		for (int32 iy = 0; iy < NY; ++iy)
		{
			const float X = -Half.X + (ix + 0.5f) * (Half.X * 2.f / NX);
			const float Y = -Half.Y + (iy + 0.5f) * (Half.Y * 2.f / NY);
			AddLight(this, FVector(X, Y, FMath::Min(Height - 80.f, 620.f)), Height > 950.f ? 2600.f : 1800.f, FMath::Max(1600.f, Height * 2.2f));
		}
	}
}

void AFGRoom::BuildContents()
{
	UWorld* World = GetWorld();
	const FVector Center = GetActorLocation();

	if (Type == EFGRoomType::Chest)
	{
		const float Yaw = EntranceSide >= 0 ? SideDir(EntranceSide).Rotation().Yaw : 0.f;
		FActorSpawnParameters Params;
		Params.Owner = this;
		const FTransform ChestT(FRotator(0.f, Yaw, 0.f), Center);
		if (AFGChest* Chest = World->SpawnActorDeferred<AFGChest>(AFGChest::StaticClass(), ChestT, this))
		{
			Chest->bWeaponChest = bWeaponChest;
			Chest->FinishSpawning(ChestT);
		}
	}
	else if (Type == EFGRoomType::Hole)
	{
		// Sign behind the hole, as seen from the entrance.
		const int32 SignSide = EntranceSide >= 0 ? Opposite(EntranceSide) : 0;
		const FVector Back = SideDir(SignSide);
		const FVector Across = FVector::CrossProduct(FVector::UpVector, Back);
		const FVector SignPos = Back * 340.f;
		const FLinearColor Wood(0.28f, 0.16f, 0.07f);
		FG::AddBox(this, nullptr, SignPos + Across * 110.f + FVector(0, 0, 110.f), FVector(16.f, 16.f, 220.f), Wood, true);
		FG::AddBox(this, nullptr, SignPos - Across * 110.f + FVector(0, 0, 110.f), FVector(16.f, 16.f, 220.f), Wood, true);
		const bool bBackX = SignSide < 2;
		FG::AddBox(this, nullptr, SignPos + FVector(0, 0, 230.f), bBackX ? FVector(12.f, 300.f, 100.f) : FVector(300.f, 12.f, 100.f), Wood, true);

		UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this);
		Text->SetMobility(EComponentMobility::Movable);
		Text->SetupAttachment(RootComponent);
		Text->SetRelativeLocation(SignPos - Back * 8.f + FVector(0, 0, 230.f)); // centred on the board
		Text->SetRelativeRotation(FRotator(0.f, (-Back).Rotation().Yaw, 0.f));
		Text->SetHorizontalAlignment(EHTA_Center);
		Text->SetVerticalAlignment(EVRTA_TextCenter);
		Text->SetWorldSize(52.f);
		Text->SetTextRenderColor(FColor(255, 235, 180));
		Text->SetText(FText::FromString(TEXT("Next Stage")));
		Text->RegisterComponent();
		AddInstanceComponent(Text);


		// Hazard rim around the hole
		const float H = HoleSize * 0.5f;
		const FLinearColor Rim(0.6f, 0.45f, 0.1f);
		FG::AddBox(this, nullptr, FVector(H + 10.f, 0, 1.f), FVector(20.f, HoleSize + 40.f, 2.f), Rim, false);
		FG::AddBox(this, nullptr, FVector(-H - 10.f, 0, 1.f), FVector(20.f, HoleSize + 40.f, 2.f), Rim, false);
		FG::AddBox(this, nullptr, FVector(0, H + 10.f, 1.f), FVector(HoleSize, 20.f, 2.f), Rim, false);
		FG::AddBox(this, nullptr, FVector(0, -H - 10.f, 1.f), FVector(HoleSize, 20.f, 2.f), Rim, false);
	}
}

bool AFGRoom::IsPlayerInside(float Margin) const
{
	APawn* P = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!P)
	{
		return false;
	}
	const FVector L = P->GetActorLocation() - GetActorLocation();
	return FMath::Abs(L.X) < Half.X - Margin && FMath::Abs(L.Y) < Half.Y - Margin && L.Z > -200.f && L.Z < Height;
}

FVector AFGRoom::RandomSpawnPoint(float MinDistFromPlayer) const
{
	const APawn* P = UGameplayStatics::GetPlayerPawn(this, 0);
	const FVector PL = P ? P->GetActorLocation() : FVector::ZeroVector;
	FVector Best = GetActorLocation();
	float BestDist = -1.f;
	for (int32 i = 0; i < 30; ++i)
	{
		const FVector C = GetActorLocation() + FVector(FMath::FRandRange(-Half.X + 200.f, Half.X - 200.f),
			FMath::FRandRange(-Half.Y + 200.f, Half.Y - 200.f), 100.f);
		const float D = FVector::Dist2D(C, PL);
		if (D >= MinDistFromPlayer)
		{
			return C;
		}
		if (D > BestDist)
		{
			BestDist = D;
			Best = C;
		}
	}
	return Best;
}

void AFGRoom::SetDoorsClosed(bool bClosed)
{
	DoorTarget = bClosed ? 1.f : 0.f;
}

void AFGRoom::StartCombat()
{
	State = EState::Fighting;
	SetDoorsClosed(true);
	if (Type == EFGRoomType::Boss)
	{
		const FVector Away = EntranceSide >= 0 ? -SideDir(EntranceSide) : FVector::ForwardVector;
		const FVector Loc = GetActorLocation() + Away * FMath::Min(Half.X, Half.Y) * 0.45f + FVector(0, 0, 175.f);
		AFGBoss* Boss = GetWorld()->SpawnActorDeferred<AFGBoss>(AFGBoss::StaticClass(), FTransform(Loc), this, nullptr,
			ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
		if (Boss)
		{
			Boss->Floor = Floor;
			Boss->FinishSpawning(FTransform(Loc));
			Alive.Add(Boss);
			bBossSpawned = true;
		}
		if (AFGCharacter* PC = Cast<AFGCharacter>(UGameplayStatics::GetPlayerPawn(this, 0)))
		{
			PC->ShowToast(FString::Printf(TEXT("Boss: %s"), Boss ? *Boss->BossName() : TEXT("?")), 3.f);
		}
	}
	else
	{
		WavesLeft = FMath::RandRange(1, 3);
		SpawnWave();
	}
}

void AFGRoom::SpawnWave()
{
	WavesLeft--;
	const int32 Count = 2 + Floor + FMath::RandRange(0, 2);
	for (int32 i = 0; i < Count; ++i)
	{
		// Weighted pick of enemy kind by floor.
		const float R = FMath::FRand();
		EFGEnemyKind Kind;
		if (Floor == 1)
		{
			Kind = R < 0.45f ? EFGEnemyKind::Grunt : (R < 0.75f ? EFGEnemyKind::Scatter : EFGEnemyKind::Bomber);
		}
		else if (Floor == 2)
		{
			Kind = R < 0.25f ? EFGEnemyKind::Grunt : (R < 0.45f ? EFGEnemyKind::Marksman : (R < 0.7f ? EFGEnemyKind::Scatter :
				(R < 0.8f ? EFGEnemyKind::ScatterMarksman : EFGEnemyKind::Bomber)));
		}
		else
		{
			Kind = R < 0.15f ? EFGEnemyKind::Grunt : (R < 0.4f ? EFGEnemyKind::Marksman : (R < 0.6f ? EFGEnemyKind::Scatter :
				(R < 0.85f ? EFGEnemyKind::ScatterMarksman : EFGEnemyKind::Bomber)));
		}

		// Stand on the floor (capsule half height) instead of dropping in from above.
		FVector Loc = RandomSpawnPoint(650.f);
		Loc.Z = GetActorLocation().Z + (Kind == EFGEnemyKind::Bomber ? 48.f : 72.f);
		const FTransform T(Loc);
		AFGEnemyBase* Enemy = nullptr;
		if (Kind == EFGEnemyKind::Bomber)
		{
			AFGBomberEnemy* B = GetWorld()->SpawnActorDeferred<AFGBomberEnemy>(AFGBomberEnemy::StaticClass(), T, this, nullptr,
				ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
			if (B)
			{
				B->Floor = Floor;
				B->FinishSpawning(T);
				Enemy = B;
			}
		}
		else
		{
			AFGShooterEnemy* S = GetWorld()->SpawnActorDeferred<AFGShooterEnemy>(AFGShooterEnemy::StaticClass(), T, this, nullptr,
				ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
			if (S)
			{
				S->Floor = Floor;
				S->Kind = Kind;
				S->FinishSpawning(T);
				Enemy = S;
			}
		}
		if (Enemy)
		{
			Alive.Add(Enemy);
			// Summon: violet sparks spiral up from the floor inside a dark cloud that hides the whole body.
			const float BodyH = Kind == EFGEnemyKind::Bomber ? 46.f : 70.f;
			FGFx::Summon(GetWorld(), Loc - FVector(0, 0, BodyH), BodyH * 2.f);
		}
	}
}

void AFGRoom::FinishCombat()
{
	State = EState::Cleared;
	SetDoorsClosed(false);
	if (FMath::FRand() < 0.5f)
	{
		AFGPickup::SpawnRandom(GetWorld(), GetActorLocation() + FVector(0, 0, 50.f));
	}
}

void AFGRoom::OnBossDefeated()
{
	State = EState::Cleared;
	SetDoorsClosed(false);

	AFGGameMode* GM = GetWorld()->GetAuthGameMode<AFGGameMode>();
	if (GM)
	{
		GM->CurrentBoss.Reset();
	}

	// Rewards in front of the door to the hole room.
	const int32 Side = ExitSide >= 0 ? ExitSide : (EntranceSide >= 0 ? Opposite(EntranceSide) : 0);
	const FVector Out = SideDir(Side);
	const float Dist = (Side < 2 ? Half.X : Half.Y) - 260.f;
	const FVector Base = GetActorLocation() + Out * Dist + FVector(0, 0, 50.f);
	// Boss rewards: two random consumables on either side of a passive item.
	const FVector Across = FVector::CrossProduct(FVector::UpVector, Out);
	AFGPickup::SpawnRandom(GetWorld(), Base + Across * 150.f);
	AFGPickup::SpawnRandom(GetWorld(), Base - Across * 150.f);
	if (GM)
	{
		bool bOk = false;
		const EFGPassive P = GM->DrawPassive(bOk);
		if (bOk)
		{
			AFGPassivePickup::SpawnPassive(GetWorld(), Base, P);
		}
		if (bLastFloor)
		{
			GM->OnFinalBossDefeated();
		}
	}
}

void AFGRoom::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bDecorative)
	{
		return;
	}

	// Minimap: entering a room reveals the rooms it connects to.
	if (!bVisited && IsPlayerInside(0.f))
	{
		bVisited = true;
		bRevealed = true;
		for (const TWeakObjectPtr<AFGRoom>& L : Links)
		{
			if (L.IsValid())
			{
				L->bRevealed = true;
			}
		}
	}

	// Doors
	if (Doors.Num() > 0 && !FMath::IsNearlyEqual(DoorAlpha, DoorTarget))
	{
		const float Speed = DoorTarget > DoorAlpha ? 7.f : 2.5f; // slam down fast, rise slower
		DoorAlpha = FMath::FInterpConstantTo(DoorAlpha, DoorTarget, DeltaSeconds, Speed);
		const float Z = FMath::Lerp(DoorH * 1.5f + 2.f, DoorH * 0.5f, DoorAlpha);
		for (UStaticMeshComponent* D : Doors)
		{
			FVector L = D->GetRelativeLocation();
			L.Z = Z;
			D->SetRelativeLocation(L);
		}
	}

	if (Type == EFGRoomType::Hole)
	{
		if (!bTransitioning)
		{
			if (APawn* P = UGameplayStatics::GetPlayerPawn(this, 0))
			{
				const FVector L = P->GetActorLocation() - GetActorLocation();
				if (L.Z < PitTriggerZ &&FMath::Abs(L.X) < HoleSize && FMath::Abs(L.Y) < HoleSize)
				{
					bTransitioning = true;
					if (AFGGameMode* GM = GetWorld()->GetAuthGameMode<AFGGameMode>())
					{
						GM->RequestNextFloor();
					}
				}
			}
		}
		return;
	}

	if (Type != EFGRoomType::Combat && Type != EFGRoomType::Boss)
	{
		return;
	}

	if (State == EState::Idle)
	{
		if (IsPlayerInside(50.f))
		{
			StartCombat();
		}
		return;
	}

	if (State != EState::Fighting)
	{
		return;
	}

	Alive.RemoveAll([](const TWeakObjectPtr<AFGEnemyBase>& E) { return !E.IsValid() || E->bDead; });

	// Safety net: nobody leaves a fight. If the player somehow got past a closing door
	// (a long frame hitch, for example), put them back just inside the room.
	if (APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(this, 0))
	{
		const FVector L = PlayerPawn->GetActorLocation() - GetActorLocation();
		const bool bOutside = FMath::Abs(L.X) > Half.X - 20.f || FMath::Abs(L.Y) > Half.Y - 20.f;
		const bool bNearby = FMath::Abs(L.X) < Half.X + 1500.f && FMath::Abs(L.Y) < Half.Y + 1500.f && L.Z > -300.f && L.Z < Height;
		if (bOutside && bNearby)
		{
			const FVector Clamped(FMath::Clamp(L.X, -Half.X + 120.f, Half.X - 120.f), FMath::Clamp(L.Y, -Half.Y + 120.f, Half.Y - 120.f), L.Z);
			PlayerPawn->SetActorLocation(GetActorLocation() + Clamped, false, nullptr, ETeleportType::TeleportPhysics);
			if (UPawnMovementComponent* Move = PlayerPawn->GetMovementComponent())
			{
				Move->StopMovementImmediately();
			}
		}
	}

	if (WaveDelay >= 0.f)
	{
		WaveDelay -= DeltaSeconds;
		if (WaveDelay < 0.f)
		{
			SpawnWave();
		}
		return;
	}

	if (Alive.Num() == 0)
	{
		if (Type == EFGRoomType::Boss)
		{
			if (bBossSpawned)
			{
				OnBossDefeated();
			}
		}
		else if (WavesLeft > 0)
		{
			WaveDelay = 1.0f;
		}
		else
		{
			FinishCombat();
		}
	}
}

// ---------------------------------------------------------------------------
// Dungeon
// ---------------------------------------------------------------------------

namespace
{
	struct FNode
	{
		EFGRoomType Type;
		FIntPoint Cell;
		int32 Parent;
	};

	const FIntPoint Dirs[4] = { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) };

	bool TryLayout(FRandomStream& R, int32 Floor, bool bNeedHole, TArray<FNode>& Out)
	{
		Out.Reset();
		TSet<FIntPoint> Occ;
		auto Add = [&](EFGRoomType T, const FIntPoint& C, int32 P)
		{
			Out.Add({ T, C, P });
			Occ.Add(C);
			return Out.Num() - 1;
		};
		auto Free = [&](const FIntPoint& C)
		{
			TArray<FIntPoint> F;
			for (const FIntPoint& D : Dirs)
			{
				if (!Occ.Contains(C + D))
				{
					F.Add(C + D);
				}
			}
			return F;
		};
		auto Pick = [&](const TArray<FIntPoint>& F) { return F[R.RandRange(0, F.Num() - 1)]; };

		const int32 TotalCombat = 10;
		const int32 Main = R.RandRange(4, 5);
		int32 Cur = Add(EFGRoomType::Start, FIntPoint(0, 0), -1);

		for (int32 i = 0; i < Main; ++i)
		{
			const TArray<FIntPoint> F = Free(Out[Cur].Cell);
			if (F.Num() == 0) return false;
			Cur = Add(EFGRoomType::Combat, Pick(F), Cur);
		}

		// Boss is at the end of the main path; the hole room hangs off it.
		{
			TArray<FIntPoint> F = Free(Out[Cur].Cell);
			if (bNeedHole)
			{
				F.RemoveAll([&](const FIntPoint& C) { return Free(C).Num() == 0; });
			}
			if (F.Num() == 0) return false;
			const int32 Boss = Add(EFGRoomType::Boss, Pick(F), Cur);
			if (bNeedHole)
			{
				const TArray<FIntPoint> H = Free(Out[Boss].Cell);
				if (H.Num() == 0) return false;
				Add(EFGRoomType::Hole, Pick(H), Boss);
			}
		}

		auto BranchFrom = [&](bool bAllowStart) -> int32
		{
			TArray<int32> Cand;
			for (int32 j = 0; j < Out.Num(); ++j)
			{
				const bool bOkType = Out[j].Type == EFGRoomType::Combat || (bAllowStart && Out[j].Type == EFGRoomType::Start);
				if (bOkType && Free(Out[j].Cell).Num() > 0)
				{
					Cand.Add(j);
				}
			}
			return Cand.Num() > 0 ? Cand[R.RandRange(0, Cand.Num() - 1)] : -1;
		};

		for (int32 i = Main; i < TotalCombat; ++i)
		{
			const int32 P = BranchFrom(true);
			if (P < 0) return false;
			Add(EFGRoomType::Combat, Pick(Free(Out[P].Cell)), P);
		}

		const int32 NumChests = 2;
		for (int32 i = 0; i < NumChests; ++i)
		{
			const int32 P = BranchFrom(false);
			if (P < 0) return false;
			Add(EFGRoomType::Chest, Pick(Free(Out[P].Cell)), P);
		}
		return true;
	}
}

AFGDungeon::AFGDungeon()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Movable);
}

void AFGDungeon::Generate(int32 Floor, int32 Seed)
{
	FRandomStream R(Seed);
	const bool bLastFloor = Floor >= 3;
	TArray<FNode> Nodes;
	for (int32 Attempt = 0; Attempt < 500; ++Attempt)
	{
		if (TryLayout(R, Floor, !bLastFloor, Nodes))
		{
			break;
		}
	}

	UWorld* World = GetWorld();
	Rooms.Reset();
	for (const FNode& N : Nodes)
	{
		const FVector Loc(N.Cell.X * CellSize, N.Cell.Y * CellSize, 0.f);
		FActorSpawnParameters Params;
		Params.Owner = this;
		AFGRoom* Room = World->SpawnActor<AFGRoom>(AFGRoom::StaticClass(), Loc, FRotator::ZeroRotator, Params);
		Room->Type = N.Type;
		Room->Cell = N.Cell;
		Room->Floor = Floor;
		Room->bLastFloor = bLastFloor;
		switch (N.Type)
		{
		case EFGRoomType::Combat:
			Room->Half = FVector2D(R.RandRange(9, 13) * 100.f, R.RandRange(9, 13) * 100.f);
			Room->Height = 750.f;
			break;
		case EFGRoomType::Boss:
			Room->Half = FVector2D(1400.f, 1400.f);
			Room->Height = 900.f;
			break;
		default: // Start, Hole and Chest rooms are small cubes
			Room->Half = FVector2D(500.f, 500.f);
			Room->Height = 1000.f;
			break;
		}
		Rooms.Add(Room);
	}

	// Doors and corridors for every parent/child link.
	for (int32 i = 0; i < Nodes.Num(); ++i)
	{
		const int32 P = Nodes[i].Parent;
		if (P < 0)
		{
			continue;
		}
		AFGRoom* Parent = Rooms[P];
		AFGRoom* Child = Rooms[i];
		const int32 Side = AFGRoom::SideFromDelta(Nodes[i].Cell - Nodes[P].Cell);
		Parent->bDoor[Side] = true;
		Child->bDoor[Side ^ 1] = true;
		Child->EntranceSide = Side ^ 1;
		Parent->Links.Add(Child);
		Child->Links.Add(Parent);
		if (Parent->Type == EFGRoomType::Boss && Child->Type == EFGRoomType::Hole)
		{
			Parent->ExitSide = Side;
		}

		const FVector Dir = AFGRoom::SideDir(Side);
		const float PH = Side < 2 ? Parent->Half.X : Parent->Half.Y;
		const float CH = Side < 2 ? Child->Half.X : Child->Half.Y;
		BuildCorridor(Parent->GetActorLocation() + Dir * (PH + WallT), Child->GetActorLocation() - Dir * (CH + WallT));
	}

	// One chest per floor holds a gun, the other a passive item.
	bool bGaveWeaponChest = false;
	for (AFGRoom* Room : Rooms)
	{
		if (Room->Type == EFGRoomType::Chest && !bGaveWeaponChest)
		{
			Room->bWeaponChest = true;
			bGaveWeaponChest = true;
		}
	}

	int32 NumCombat = 0, NumChest = 0;
	for (AFGRoom* Room : Rooms)
	{
		Room->Build();
		NumCombat += Room->Type == EFGRoomType::Combat;
		NumChest += Room->Type == EFGRoomType::Chest;
	}
	UE_LOG(LogTemp, Display, TEXT("FG floor %d generated: %d rooms, %d combat, %d chest"), Floor, Rooms.Num(), NumCombat, NumChest);

	if (Rooms.Num() > 0)
	{
		AFGRoom* Start = Rooms[0];

		// Scenery: the hole room of the floor above, seen through the start room's ceiling shaft.
		// Its floor slab sits right on top of the shaft, so its hole lines up with it.
		{
			const FVector Loc = Start->GetActorLocation() + FVector(0, 0, Start->Height + WallT + StartShaftLen + WallT);
			FActorSpawnParameters Params;
			Params.Owner = this;
			CeilingRoom = World->SpawnActor<AFGRoom>(AFGRoom::StaticClass(), Loc, FRotator::ZeroRotator, Params);
			CeilingRoom->Type = EFGRoomType::Hole;
			CeilingRoom->bDecorative = true;
			CeilingRoom->Cell = Start->Cell;
			CeilingRoom->Floor = FMath::Max(1, Floor - 1);
			CeilingRoom->Half = Start->Half;
			CeilingRoom->Height = Start->Height;
			CeilingRoom->SetActorTickEnabled(false);
			CeilingRoom->Build();
		}


		SpawnLocation = Start->GetActorLocation() + FVector(0, 0, Start->Height + 600.f);
		SpawnYaw = 0.f;
		for (int32 Side = 0; Side < 4; ++Side)
		{
			if (Start->bDoor[Side])
			{
				SpawnYaw = AFGRoom::SideDir(Side).Rotation().Yaw;
				break;
			}
		}
	}
}

void AFGDungeon::BuildCorridor(const FVector& From, const FVector& To)
{
	const FVector Delta = To - From;
	const float Len = Delta.Size();
	if (Len < 1.f)
	{
		return;
	}
	const FVector Mid = (From + To) * 0.5f - GetActorLocation();
	const bool bX = FMath::Abs(Delta.X) > FMath::Abs(Delta.Y);
	auto Sz = [bX](float Along, float Across, float Z) { return bX ? FVector(Along, Across, Z) : FVector(Across, Along, Z); };
	const FVector AcrossDir = bX ? FVector(0, 1, 0) : FVector(1, 0, 0);

	FG::AddBox(this, nullptr, Mid + FVector(0, 0, -WallT * 0.5f), Sz(Len, DoorW + WallT * 2.f, WallT), FloorColor, true);
	FG::AddBox(this, nullptr, Mid + FVector(0, 0, DoorH + WallT * 0.5f), Sz(Len, DoorW + WallT * 2.f, WallT), CeilingColor, true);
	FG::AddBox(this, nullptr, Mid + AcrossDir * (DoorW * 0.5f + WallT * 0.5f) + FVector(0, 0, DoorH * 0.5f), Sz(Len, WallT, DoorH), WallColor, true);
	FG::AddBox(this, nullptr, Mid - AcrossDir * (DoorW * 0.5f + WallT * 0.5f) + FVector(0, 0, DoorH * 0.5f), Sz(Len, WallT, DoorH), WallColor, true);
	AddLight(this, Mid + FVector(0, 0, DoorH - 60.f), 500.f, FMath::Max(700.f, Len * 0.8f));
}

void AFGDungeon::Destroyed()
{
	for (AFGRoom* Room : Rooms)
	{
		if (IsValid(Room))
		{
			Room->Destroy();
		}
	}
	Rooms.Reset();
	if (IsValid(CeilingRoom))
	{
		CeilingRoom->Destroy();
	}
	CeilingRoom = nullptr;
	Super::Destroyed();
}
