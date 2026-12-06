#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FGTypes.h"
#include "FGRoom.generated.h"

class AFGEnemyBase;
class UStaticMeshComponent;

namespace FGLayout
{
	constexpr float CellSize = 3600.f;
	constexpr float WallT = 50.f;
	constexpr float DoorW = 300.f;
	constexpr float DoorH = 340.f;
	constexpr float HoleSize = 400.f;
}

/** One room: a box of floor, walls and ceiling, built at runtime from simple shapes. */
UCLASS()
class AFGRoom : public AActor
{
	GENERATED_BODY()

public:
	AFGRoom();

	/** Builds geometry and contents. Call once after setting the fields below. */
	void Build();

	virtual void Tick(float DeltaSeconds) override;

	// --- Layout, set by the dungeon ---
	EFGRoomType Type = EFGRoomType::Combat;
	FIntPoint Cell = FIntPoint::ZeroValue;
	FVector2D Half = FVector2D(1000.f, 1000.f); // interior half size
	float Height = 750.f;
	int32 Floor = 1;
	bool bLastFloor = false;
	/** Chest rooms: the chest holds a gun. */
	bool bWeaponChest = false;
	/** Doors per side: 0 = +X, 1 = -X, 2 = +Y, 3 = -Y */
	bool bDoor[4] = { false, false, false, false };
	/** Side that leads back toward the start (chest/hole/boss use it for facing). */
	int32 EntranceSide = -1;
	/** On the boss room, the side that leads to the hole room. */
	int32 ExitSide = -1;
	/** Scenery only: the "previous floor" hole room seen through the start room's ceiling. Never ticks or triggers. */
	bool bDecorative = false;

	static FVector SideDir(int32 Side);
	static int32 SideFromDelta(const FIntPoint& Delta);

	bool IsPlayerInside(float Margin) const;

	// --- Minimap ---
	TArray<TWeakObjectPtr<AFGRoom>> Links;
	bool bVisited = false;
	bool bRevealed = false;
	bool IsFighting() const { return State == EState::Fighting; }
	void DebugSpawnWave() { WavesLeft++; SpawnWave(); }

private:
	void BuildWall(int32 Side);
	void BuildFloorAndCeiling();
	void BuildTorches(int32 Side);
	void BuildLights();
	void BuildShaft(float Bottom, float Top, bool bCapTop, bool bCapBottom, bool bFadeDown = false);
	void BuildContents();

	void StartCombat();
	void SpawnWave();
	void FinishCombat();
	void OnBossDefeated();
	void SetDoorsClosed(bool bClosed);
	FVector RandomSpawnPoint(float MinDistFromPlayer) const;

	enum class EState : uint8 { Idle, Fighting, Cleared };
	EState State = EState::Idle;
	int32 WavesLeft = 0;
	float WaveDelay = -1.f;
	bool bBossSpawned = false;
	bool bTransitioning = false;

	TArray<TWeakObjectPtr<AFGEnemyBase>> Alive;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Doors;
	float DoorAlpha = 0.f;   // 0 open, 1 closed
	float DoorTarget = 0.f;
};

/** Generates the floor layout and owns the corridors. */
UCLASS()
class AFGDungeon : public AActor
{
	GENERATED_BODY()

public:
	AFGDungeon();

	void Generate(int32 Floor, int32 Seed);
	virtual void Destroyed() override;

	FVector SpawnLocation = FVector::ZeroVector;
	float SpawnYaw = 0.f;

	UPROPERTY()
	TArray<TObjectPtr<AFGRoom>> Rooms;

	/** Scenery hole room above the start room (not part of the layout or minimap). */
	UPROPERTY()
	TObjectPtr<AFGRoom> CeilingRoom;

private:
	void BuildCorridor(const FVector& From, const FVector& To);
};
