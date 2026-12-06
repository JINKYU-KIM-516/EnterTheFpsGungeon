#include "FGGameMode.h"

#include "FGCharacter.h"
#include "FGEffect.h"
#include "FGFx.h"
#include "FGEnemy.h"
#include "FGHUD.h"
#include "Kismet/GameplayStatics.h"
#include "FGSound.h"
#include "FGItems.h"
#include "FGProjectile.h"
#include "FGProjectilePool.h"
#include "FGRoom.h"
#include "Camera/CameraComponent.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

AFGGameMode::AFGGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true; // the smoke test drives the pause menu
	DefaultPawnClass = AFGCharacter::StaticClass();
	HUDClass = AFGHUD::StaticClass();

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Mat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	CookedAssets.Add(Cube.Object);
	CookedAssets.Add(Sphere.Object);
	CookedAssets.Add(Cylinder.Object);
	CookedAssets.Add(Cone.Object);
	CookedAssets.Add(Mat.Object);
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FxGlow(TEXT("/Game/FX/M_FX_Glow.M_FX_Glow"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FxSmoke(TEXT("/Game/FX/M_FX_Smoke.M_FX_Smoke"));
	CookedAssets.Add(FxGlow.Object);
	CookedAssets.Add(FxSmoke.Object);
}

void AFGGameMode::ResetPassivePool()
{
	PassivePool.Reset();
	for (int32 i = 0; i < static_cast<int32>(EFGPassive::Count); ++i)
	{
		PassivePool.Add(static_cast<EFGPassive>(i));
	}
}

EFGPassive AFGGameMode::DrawPassive(bool& bOk)
{
	bOk = PassivePool.Num() > 0;
	if (!bOk)
	{
		return EFGPassive::VitalCore;
	}
	const int32 Index = FMath::RandRange(0, PassivePool.Num() - 1);
	const EFGPassive P = PassivePool[Index];
	PassivePool.RemoveAt(Index);
	return P;
}

EFGWeapon AFGGameMode::DrawWeapon(bool& bOk)
{
	// Guns the player doesn't have and that haven't been handed out yet this run.
	TArray<EFGWeapon> Options;
	const AFGCharacter* P = Cast<AFGCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	for (int32 i = 0; i < static_cast<int32>(EFGWeapon::Count); ++i)
	{
		const EFGWeapon W = static_cast<EFGWeapon>(i);
		if (W != EFGWeapon::Pistol && !WeaponsHandedOut.Contains(W) && !(P && P->HasWeapon(W)))
		{
			Options.Add(W);
		}
	}
	bOk = Options.Num() > 0;
	if (!bOk)
	{
		return EFGWeapon::Pistol;
	}
	const EFGWeapon W = Options[FMath::RandRange(0, Options.Num() - 1)];
	WeaponsHandedOut.Add(W);
	return W;
}

void AFGGameMode::DebugGoToFloor(int32 NewFloor, bool bBossRoom)
{
	Floor = FMath::Clamp(NewFloor, 1, LastFloor);
	bGameOver = false;
	bVictory = false;
	ClearFloor();
	BuildFloor();
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	AFGCharacter* P = PC ? Cast<AFGCharacter>(PC->GetPawn()) : nullptr;
	if (!P)
	{
		return;
	}
	if (bBossRoom)
	{
		for (AFGRoom* R : Dungeon->Rooms)
		{
			if (R && R->Type == EFGRoomType::Boss)
			{
				// Just inside the boss room's entrance, so the fight starts right away.
				const FVector In = AFGRoom::SideDir(R->EntranceSide);
				const float Half = R->EntranceSide < 2 ? R->Half.X : R->Half.Y;
				P->SetActorLocation(R->GetActorLocation() + In * (Half - 180.f) + FVector(0, 0, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
				PC->SetControlRotation((-In).Rotation());
				break;
			}
		}
	}
	else
	{
		P->TeleportForNewFloor(Dungeon->SpawnLocation);
		PC->SetControlRotation(FRotator(0.f, Dungeon->SpawnYaw, 0.f));
	}
	P->ShowToast(FString::Printf(TEXT("Floor %d%s"), Floor, bBossRoom ? TEXT(" - boss") : TEXT("")), 2.f);
}

void AFGGameMode::BuildFloor()
{
	if (PassivePool.Num() == 0 && Floor == 1)
	{
		ResetPassivePool();
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Dungeon = GetWorld()->SpawnActor<AFGDungeon>(AFGDungeon::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	Dungeon->Generate(Floor, FMath::Rand());
}

void AFGGameMode::ClearFloor()
{
	UWorld* World = GetWorld();
	CurrentBoss.Reset();
	for (TActorIterator<AFGEnemyBase> It(World); It; ++It) It->Destroy();
	if (UFGProjectilePool* Pool = UFGProjectilePool::Get(World)) Pool->ReleaseAll(); // bullets stay pooled across floors
	for (TActorIterator<AFGPickup> It(World); It; ++It) It->Destroy();
	for (TActorIterator<AFGPassivePickup> It(World); It; ++It) It->Destroy();
	for (TActorIterator<AFGChest> It(World); It; ++It) It->Destroy();
	for (TActorIterator<AFGWeaponPickup> It(World); It; ++It) It->Destroy();
	if (AFGFxManager* Fx = AFGFxManager::Get(World))
	{
		Fx->ClearTorches();
	}
	for (TActorIterator<AFGEffect> It(World); It; ++It) It->Destroy();
	if (Dungeon)
	{
		Dungeon->Destroy();
		Dungeon = nullptr;
	}
}

void AFGGameMode::StartPlay()
{
	// Fixed exposure so rooms keep the same brightness and the wall colors read true.
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (APostProcessVolume* PPV = GetWorld()->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, Params))
	{
		PPV->bUnbound = true;
		PPV->Settings.bOverride_AutoExposureMinBrightness = true;
		PPV->Settings.bOverride_AutoExposureMaxBrightness = true;
		PPV->Settings.AutoExposureMinBrightness = ExposureEV;
		PPV->Settings.AutoExposureMaxBrightness = ExposureEV;
		PPV->Settings.bOverride_VignetteIntensity = true;
		PPV->Settings.VignetteIntensity = 0.5f;
	}
	Super::StartPlay();
}

void AFGGameMode::RestartPlayer(AController* NewPlayer)
{
	if (!Dungeon)
	{
		BuildFloor();
	}
	const FRotator Rot(0.f, Dungeon->SpawnYaw, 0.f);
	RestartPlayerAtTransform(NewPlayer, FTransform(Rot, Dungeon->SpawnLocation));
	if (NewPlayer)
	{
		NewPlayer->SetControlRotation(Rot);
	}
	if (APlayerController* PC = Cast<APlayerController>(NewPlayer))
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->bShowMouseCursor = false;
	}
}

void AFGGameMode::RequestNextFloor()
{
	if (bFloorChangePending || bGameOver || bVictory)
	{
		return;
	}
	bFloorChangePending = true;
	GetWorldTimerManager().SetTimerForNextTick(this, &AFGGameMode::DoNextFloor);
}

void AFGGameMode::DoNextFloor()
{
	bFloorChangePending = false;
	Floor = FMath::Min(Floor + 1, LastFloor);
	ClearFloor();
	BuildFloor();
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (AFGCharacter* P = Cast<AFGCharacter>(PC->GetPawn()))
		{
			P->TeleportForNewFloor(Dungeon->SpawnLocation);
			PC->SetControlRotation(FRotator(0.f, Dungeon->SpawnYaw, 0.f));
			P->ShowToast(FString::Printf(TEXT("Floor %d"), Floor), 3.f);
		}
	}
}

void AFGGameMode::RescuePlayer(AFGCharacter* Player)
{
	if (Player && Dungeon)
	{
		Player->TeleportForNewFloor(Dungeon->SpawnLocation);
	}
}

void AFGGameMode::OnPlayerDied()
{
	bGameOver = true;
}

void AFGGameMode::OnFinalBossDefeated()
{
	bVictory = true;
	if (UFGProjectilePool* Pool = UFGProjectilePool::Get(this))
	{
		Pool->ReleaseAll();
	}
}

void AFGGameMode::RestartRun()
{
	// Deferred: this is called from the pawn's own input handler.
	GetWorldTimerManager().SetTimerForNextTick(this, &AFGGameMode::DoRestartRun);
}

void AFGGameMode::DoRestartRun()
{
	bGameOver = false;
	bVictory = false;
	Floor = 1;
	WeaponsHandedOut.Reset();
	RunTime = 0.f;
	PassivePool.Reset();
	ClearFloor();

	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (PC)
	{
		if (APawn* Old = PC->GetPawn())
		{
			PC->UnPossess();
			Old->Destroy();
		}
		RestartPlayer(PC);
	}
}

void AFGGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bGameOver && !bVictory && !UGameplayStatics::IsGamePaused(this))
	{
		RunTime += DeltaSeconds;
	}
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("FGAutoTest")))
	{
		TickAutoTest(DeltaSeconds);
	}
#endif
}

#if !UE_BUILD_SHIPPING
// Development-only smoke test: visits rooms, fights, and saves screenshots. Run with -FGAutoTest.
void AFGGameMode::TickAutoTest(float DeltaSeconds)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	AFGCharacter* P = PC ? Cast<AFGCharacter>(PC->GetPawn()) : nullptr;
	if (!P || !Dungeon)
	{
		return;
	}
	const float Prev = AutoTestTime;
	AutoTestTime += DeltaSeconds;
	auto At = [&](float T) { return Prev < T && AutoTestTime >= T; };
	auto Shot = [&](const TCHAR* Name)
	{
		const FString Path = FPaths::ProjectSavedDir() / TEXT("AutoTest") / FString(Name) + TEXT(".png");
		FScreenshotRequest::RequestScreenshot(Path, true, false);
		UE_LOG(LogTemp, Display, TEXT("FGAutoTest screenshot %s HP=%d Armor=%d Floor=%d"), *Path, P->Health, P->Armor, Floor);
	};
	auto FindRoom = [&](EFGRoomType Type) -> AFGRoom*
	{
		for (AFGRoom* R : Dungeon->Rooms)
		{
			if (R && R->Type == Type) return R;
		}
		return nullptr;
	};
	auto GoTo = [&](AFGRoom* R, const FVector& Offset)
	{
		if (R)
		{
			P->SetActorLocation(R->GetActorLocation() + Offset + FVector(0, 0, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
		}
	};
	// Keep the player alive so the whole tour runs.
	if (P->Health < 2) P->Health = P->MaxHealth;

	// Look up through the start room's ceiling shaft at the scenery hole room above.
	if (At(2.2f))
	{
		if (AFGRoom* R = FindRoom(EFGRoomType::Start))
		{
			GoTo(R, FVector(-330.f, 0.f, 0.f));
			PC->SetControlRotation(FRotator(72.f, 0.f, 0.f));
		}
	}
	if (At(2.6f)) Shot(TEXT("00_start_ceiling"));
	if (At(3.f)) Shot(TEXT("01_start_room"));
	// Escape test: step past the combat trigger, then dodge straight back out the door the moment combat starts.
	if (At(3.3f))
	{
		if (AFGRoom* R = FindRoom(EFGRoomType::Combat))
		{
			const FVector Door = AFGRoom::SideDir(R->EntranceSide);
			const float Half = R->EntranceSide < 2 ? R->Half.X : R->Half.Y;
			P->SetActorLocation(R->GetActorLocation() + Door * (Half - 90.f) + FVector(0, 0, 95.f), false, nullptr, ETeleportType::TeleportPhysics);
			PC->SetControlRotation(Door.Rotation());
			AutoTestEscapeDodged = false;
			UE_LOG(LogTemp, Display, TEXT("FGAutoTest escape test: room half=%.0f, start offset=%.0f"), Half, Half - 90.f);
		}
	}
	if (AutoTestTime > 3.3f && AutoTestTime < 3.9f && !AutoTestEscapeDodged)
	{
		AFGRoom* R = FindRoom(EFGRoomType::Combat);
		if (R && R->IsFighting())
		{
			AutoTestEscapeDodged = true;
			P->DebugDodge(AFGRoom::SideDir(R->EntranceSide));
		}
	}
	if (At(3.95f))
	{
		if (AFGRoom* R = FindRoom(EFGRoomType::Combat))
		{
			const FVector Door = AFGRoom::SideDir(R->EntranceSide);
			const float Along = FVector::DotProduct(P->GetActorLocation() - R->GetActorLocation(), Door);
			UE_LOG(LogTemp, Display, TEXT("FGAutoTest escape test: combat started=%s, dodged=%s, player offset toward door=%.0f, still inside room=%s"),
				R->IsFighting() ? TEXT("yes") : TEXT("no"), AutoTestEscapeDodged ? TEXT("yes") : TEXT("no"), Along,
				R->IsPlayerInside(0.f) ? TEXT("yes") : TEXT("no (ESCAPED)"));
		}
	}	// Safety net test: drop the player in the corridor outside the fighting room; they should be put back.
	if (At(3.96f))
	{
		if (AFGRoom* R = FindRoom(EFGRoomType::Combat))
		{
			const FVector Door = AFGRoom::SideDir(R->EntranceSide);
			const float Half = R->EntranceSide < 2 ? R->Half.X : R->Half.Y;
			P->SetActorLocation(R->GetActorLocation() + Door * (Half + 250.f) + FVector(0, 0, 95.f), false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
	if (At(3.99f))
	{
		if (AFGRoom* R = FindRoom(EFGRoomType::Combat))
		{
			UE_LOG(LogTemp, Display, TEXT("FGAutoTest leash test: player back inside fighting room=%s"), R->IsPlayerInside(0.f) ? TEXT("yes") : TEXT("NO"));
		}
	}
	if (At(4.f)) { GoTo(FindRoom(EFGRoomType::Combat), FVector::ZeroVector); }
	if (At(11.5f))
	{
		// Death animation: kill the nearest shooter and catch it mid-fall.
		AFGShooterEnemy* Near = nullptr;
		float Best = 1e9f;
		for (TActorIterator<AFGShooterEnemy> It(GetWorld()); It; ++It)
		{
			const float D = FVector::Dist(It->GetActorLocation(), P->GetActorLocation());
			if (!It->bDead && D < Best) { Best = D; Near = *It; }
		}
		if (!Near)
		{
			// Everyone is already dead: spawn one to kill.
			const FTransform T(P->GetActorLocation() + P->GetActorForwardVector() * 400.f + FVector(0, 0, 20.f));
			Near = GetWorld()->SpawnActorDeferred<AFGShooterEnemy>(AFGShooterEnemy::StaticClass(), T, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
			Near->FinishSpawning(T);
		}
		P->SetFireHeld(false);
		PC->SetControlRotation((Near->GetActorLocation() - P->Camera->GetComponentLocation()).Rotation());
		AutoTestGrunt = Near;
	}
	if (At(11.8f) && AutoTestGrunt.IsValid()) AutoTestGrunt->TakeHit(100000.f);
	if (At(12.05f)) Shot(TEXT("03b_death_falling"));
	if (At(12.5f)) Shot(TEXT("03c_death_down"));
	if (At(13.05f))
	{
		// Summon effect: spawn a wave and look at the closest newcomer.
		if (AFGRoom* R = FindRoom(EFGRoomType::Combat))
		{
			R->DebugSpawnWave();
			AFGEnemyBase* Near = nullptr;
			float Best = 1e9f;
			for (TActorIterator<AFGEnemyBase> It(GetWorld()); It; ++It)
			{
				const float D = FVector::Dist(It->GetActorLocation(), P->GetActorLocation());
				if (!It->bDead && D < Best) { Best = D; Near = *It; }
			}
			if (Near)
			{
				PC->SetControlRotation((Near->GetActorLocation() - FVector(0, 0, 40.f) - P->Camera->GetComponentLocation()).Rotation());
			}
		}
	}
	if (At(13.12f)) Shot(TEXT("03d_summon_start"));
	if (At(13.35f)) Shot(TEXT("03e_summon_mid"));
	if (AutoTestTime > 5.f && AutoTestTime < 13.f)
	{
		// Aim at the nearest enemy and shoot.
		AFGEnemyBase* Best = nullptr;
		float BestD = 1e9f;
		for (TActorIterator<AFGEnemyBase> It(GetWorld()); It; ++It)
		{
			const float D = FVector::Dist(It->GetActorLocation(), P->GetActorLocation());
			if (!It->bDead && D < BestD) { BestD = D; Best = *It; }
		}
		if (Best)
		{
			PC->SetControlRotation((Best->GetActorLocation() - P->Camera->GetComponentLocation()).Rotation());
		}
		P->SetFireHeld(Best != nullptr);
	}
	if (At(5.5f)) Shot(TEXT("02_combat_start"));
	if (At(8.f))
	{
		Shot(TEXT("03_combat_mid"));
		UE_LOG(LogTemp, Display, TEXT("FGAutoTest sounds started so far: %d"), FGSound::NumStarted);
	}
	if (At(13.f)) { P->SetFireHeld(false); Shot(TEXT("04_combat_after")); }
	if (At(14.f))
	{
		AFGRoom* Boss = FindRoom(EFGRoomType::Boss);
		GoTo(Boss, Boss ? AFGRoom::SideDir(Boss->EntranceSide) * 900.f : FVector::ZeroVector);
	}
	if (At(15.f) || At(16.5f))
	{
		for (TActorIterator<AFGBoss> It(GetWorld()); It; ++It)
		{
			PC->SetControlRotation((It->GetActorLocation() - P->Camera->GetComponentLocation()).Rotation());
		}
	}
	if (At(17.f)) Shot(TEXT("05_boss"));
	if (At(18.35f)) Shot(TEXT("05b_boss_falling"));
	if (At(18.9f)) Shot(TEXT("05c_boss_down"));
	if (At(18.f))
	{
		for (TActorIterator<AFGBoss> It(GetWorld()); It; ++It) It->TakeHit(100000.f);
	}
	if (At(19.f))
	{
		AFGRoom* Boss = FindRoom(EFGRoomType::Boss);
		if (Boss)
		{
			const FVector Out = AFGRoom::SideDir(Boss->ExitSide);
			const float Half = Boss->ExitSide < 2 ? Boss->Half.X : Boss->Half.Y;
			GoTo(Boss, Out * (Half - 700.f));
			PC->SetControlRotation(Out.Rotation() + FRotator(-20.f, 0.f, 0.f));
		}
	}
	if (At(20.f)) Shot(TEXT("06_boss_rewards"));
	if (At(21.f))
	{
		AFGRoom* Hole = FindRoom(EFGRoomType::Hole);
		if (Hole)
		{
			GoTo(Hole, AFGRoom::SideDir(Hole->EntranceSide) * 380.f);
			PC->SetControlRotation((-AFGRoom::SideDir(Hole->EntranceSide)).Rotation() + FRotator(-10.f, 0.f, 0.f));
		}
	}
	if (At(22.f)) Shot(TEXT("07_hole_room"));
	if (At(22.2f))
	{
		if (AFGRoom* Hole = FindRoom(EFGRoomType::Hole))
		{
			GoTo(Hole, AFGRoom::SideDir(Hole->EntranceSide) * 260.f);
			PC->SetControlRotation((-AFGRoom::SideDir(Hole->EntranceSide)).Rotation() + FRotator(-60.f, 0.f, 0.f));
		}
	}
	if (At(22.6f)) Shot(TEXT("07b_hole_pit"));
	if (At(23.f)) { GoTo(FindRoom(EFGRoomType::Hole), FVector(0, 0, -100.f)); }
	if (At(26.f)) Shot(TEXT("08_next_floor"));
	if (At(27.f))
	{
		AFGRoom* Chest = FindRoom(EFGRoomType::Chest);
		if (Chest)
		{
			GoTo(Chest, AFGRoom::SideDir(Chest->EntranceSide) * 300.f);
			PC->SetControlRotation((-AFGRoom::SideDir(Chest->EntranceSide)).Rotation() + FRotator(-25.f, 0.f, 0.f));
		}
	}
	if (At(28.f)) Shot(TEXT("09_chest_room"));
	if (At(28.2f))
	{
		int32 WeaponChests = 0;
		for (TActorIterator<AFGChest> It(GetWorld()); It; ++It)
		{
			WeaponChests += It->bWeaponChest ? 1 : 0;
			It->Open();
		}
		int32 Guns = 0;
		for (TActorIterator<AFGWeaponPickup> It(GetWorld()); It; ++It) Guns++;
		UE_LOG(LogTemp, Display, TEXT("FGAutoTest chests: weapon chests=%d, guns dropped=%d"), WeaponChests, Guns);
	}
	if (At(28.9f)) Shot(TEXT("09b_chest_opened"));
	if (At(29.12f)) Shot(TEXT("09c_explosion"));
	if (At(29.5f)) Shot(TEXT("09d_explosion_smoke"));
	if (At(28.5f))
	{
		// Bomber blast vs. other monsters: put a grunt next to a bomber and detonate it.
		const FVector Base = P->GetActorLocation() + P->GetActorForwardVector() * 500.f;
		const FTransform TB(Base + FVector(0, 0, 60.f));
		const FTransform TG(Base + P->GetActorRightVector() * 150.f + FVector(0, 0, 80.f));
		AFGShooterEnemy* G = GetWorld()->SpawnActorDeferred<AFGShooterEnemy>(AFGShooterEnemy::StaticClass(), TG, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
		G->FinishSpawning(TG);
		AutoTestGrunt = G;
		AFGBomberEnemy* B = GetWorld()->SpawnActorDeferred<AFGBomberEnemy>(AFGBomberEnemy::StaticClass(), TB, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
		B->FinishSpawning(TB);
		AutoTestBomber = B;
	}
	if (At(29.f))
	{
		if (AutoTestBomber.IsValid()) AutoTestBomber->TakeHit(1000.f);
		UE_LOG(LogTemp, Display, TEXT("FGAutoTest bomber blast: grunt killed = %s"),
			(!AutoTestGrunt.IsValid() || AutoTestGrunt->bDead) ? TEXT("yes") : TEXT("no"));
	}
	if (At(29.5f))
	{
		// Line up one of each consumable in front of the player.
		const FVector Fwd = P->GetActorForwardVector();
		const FVector Right = P->GetActorRightVector();
		const FVector Base = P->GetActorLocation() + Fwd * 170.f + FVector(0, 0, -10.f);
		AFGPickup::SpawnPickup(GetWorld(), Base - Right * 105.f, EFGPickupType::Heart);
		AFGPickup::SpawnPickup(GetWorld(), Base - Right * 35.f, EFGPickupType::Armor);
		AFGPickup::SpawnPickup(GetWorld(), Base + Right * 35.f, EFGPickupType::Blank);
		AFGPickup::SpawnPickup(GetWorld(), Base + Right * 105.f, EFGPickupType::Key);
		AFGPickup::SpawnPickup(GetWorld(), Base + Fwd * 110.f, EFGPickupType::Ammo);
		PC->SetControlRotation(FRotator(-12.f, Fwd.Rotation().Yaw, 0.f));
		P->Health = P->MaxHealth;
	}
	if (At(30.3f)) Shot(TEXT("10_pickups"));
	if (At(30.8f)) { P->Health = 3; if (AFGHUD* Hud = PC->GetHUD<AFGHUD>()) Hud->ToggleMenu(); }
	if (At(31.3f)) Shot(TEXT("11_pause_menu"));
	if (At(31.6f)) { if (AFGHUD* Hud = PC->GetHUD<AFGHUD>()) Hud->ShowSettingsPage(); }
	if (At(32.1f)) Shot(TEXT("12_settings"));
	AFGHUD* Hud = PC->GetHUD<AFGHUD>();
	if (At(32.4f) && Hud) { Hud->ToggleMenu(); Hud->ToggleMenu(); } // settings -> main -> closed
	if (At(32.6f) && Hud) { Hud->ExecuteCommand(TEXT("give smg")); PC->SetControlRotation(FRotator(-5.f, P->GetActorRotation().Yaw + 180.f, 0.f)); P->SetFireHeld(true); }
	if (At(33.2f)) Shot(TEXT("13_smg"));
	if (At(33.6f) && Hud) { P->SetFireHeld(false); Hud->ExecuteCommand(TEXT("give bazooka")); }
	if (At(34.0f)) P->SetFireHeld(true);
	if (At(34.15f)) { P->SetFireHeld(false); Shot(TEXT("14_bazooka_rocket")); }
	if (At(34.6f) && Hud) { Hud->ExecuteCommand(TEXT("give shotgun")); }
	if (At(34.9f)) P->SetFireHeld(true);
	if (At(34.97f)) { P->SetFireHeld(false); Shot(TEXT("15b_shotgun")); }
	if (At(35.1f) && Hud) Hud->ExecuteCommand(TEXT("give sniper"));
	if (At(35.3f))
	{
		// Ammo box test: drain spares, then refill (held 100%, others 50%).
		P->RefillAmmo(-1.f, -1.f);
		P->RefillAmmo(1.f, 0.5f);
		FString Line;
		P->SelectWeapon(P->WeaponIndex);
		for (int32 i = 0; i < P->Weapons.Num(); ++i) { P->SelectWeapon(i); Line += FString::Printf(TEXT("%s=%d "), *FG::WeaponName(P->Weapons[i]), P->Reserve); }
		P->SelectWeapon(P->Weapons.Find(EFGWeapon::Sniper));
		UE_LOG(LogTemp, Display, TEXT("FGAutoTest ammo after refill (sniper held): %s"), *Line);
	}
	if (At(35.5f)) Shot(TEXT("15_sniper"));
	if (At(35.8f) && Hud) { Hud->ToggleConsole(); Hud->ExecuteCommand(TEXT("inv")); Hud->ExecuteCommand(TEXT("give")); }
	if (At(36.3f)) Shot(TEXT("16_console"));
	if (At(36.6f) && Hud) { Hud->ExecuteCommand(TEXT("floor3 boss")); Hud->ToggleConsole(); }
	if (At(38.5f)) Shot(TEXT("17_floor3_boss"));
	if (At(38.7f))
	{
		// Torch close-up: stand near a side wall of the boss room and look at it.
		if (AFGRoom* R = FindRoom(EFGRoomType::Boss))
		{
			const int32 Side = R->EntranceSide < 2 ? 2 : 0; // a wall without the entrance door
			const FVector Wall = AFGRoom::SideDir(Side);
			const float Half = Side < 2 ? R->Half.X : R->Half.Y;
			const FVector Along = FVector::CrossProduct(FVector::UpVector, Wall);
			P->SetActorLocation(R->GetActorLocation() + Wall * (Half - 260.f) + Along * 325.f + FVector(0, 0, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			PC->SetControlRotation(Wall.Rotation() + FRotator(18.f, 0.f, 0.f));
			if (UFGProjectilePool* Pool = UFGProjectilePool::Get(this)) Pool->ReleaseAll();
		}
	}
	if (At(39.2f)) Shot(TEXT("18_torch"));
	// Frame-time sample for the projectile pool comparison (fg.ProjectilePool 1 vs 0): the floor 3 boss fight.
	if (AutoTestTime > 36.8f && AutoTestTime < 38.6f)
	{
		AutoBossFrames++;
		AutoBossSeconds += DeltaSeconds;
		AutoBossMaxDt = FMath::Max(AutoBossMaxDt, DeltaSeconds);
	}
	if (At(39.5f))
	{
		const UFGProjectilePool* Pool = UFGProjectilePool::Get(this);
		UE_LOG(LogTemp, Display, TEXT("FGAutoTest projectile pool: %s"), Pool ? *Pool->DescribeStats() : TEXT("missing"));
		UE_LOG(LogTemp, Display, TEXT("FGAutoTest boss frames: %d frames, avg %.2f ms, worst %.2f ms"), AutoBossFrames,
			AutoBossFrames > 0 ? AutoBossSeconds * 1000.0 / AutoBossFrames : 0.0, AutoBossMaxDt * 1000.f);
	}
	if (At(39.6f)) FPlatformMisc::RequestExit(false);
}
#endif
