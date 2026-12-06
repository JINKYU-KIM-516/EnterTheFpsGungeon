#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "FGTypes.h"
#include "FGGameMode.generated.h"

class AFGBoss;
class AFGEnemyBase;
class AFGCharacter;
class AFGDungeon;

UCLASS()
class AFGGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AFGGameMode();

	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void StartPlay() override;

	/** Fixed exposure in EV100. */
	float ExposureEV = 6.0f;

	/** Called by the hole room. The switch happens on the next tick. */
	void RequestNextFloor();
	void OnPlayerDied();
	void OnFinalBossDefeated();
	void RestartRun();
	void RescuePlayer(AFGCharacter* Player);

	/** Takes a random passive item that the player doesn't have yet. */
	EFGPassive DrawPassive(bool& bOk);

	/** Takes a random gun the player doesn't have yet. */
	EFGWeapon DrawWeapon(bool& bOk);

	/** Debug console: jump to the start (or the boss room) of a floor. */
	void DebugGoToFloor(int32 NewFloor, bool bBossRoom);

	/** Removes a passive from the pool (the debug console handed it out). */
	void RemoveFromPassivePool(EFGPassive P) { PassivePool.Remove(P); }

	int32 Floor = 1;
	static constexpr int32 LastFloor = 3;
	bool bGameOver = false;
	bool bVictory = false;
	float RunTime = 0.f;

	TWeakObjectPtr<AFGBoss> CurrentBoss;

	AFGDungeon* GetDungeon() const { return Dungeon; }

	virtual void Tick(float DeltaSeconds) override;

private:
	void BuildFloor();
	void ClearFloor();
	void DoNextFloor();
	void DoRestartRun();
	void ResetPassivePool();

#if !UE_BUILD_SHIPPING
	void TickAutoTest(float DeltaSeconds);
	float AutoTestTime = 0.f;
	bool AutoTestEscapeDodged = false;
	TWeakObjectPtr<AFGEnemyBase> AutoTestGrunt;
	TWeakObjectPtr<AFGEnemyBase> AutoTestBomber;
	int32 AutoBossFrames = 0;
	double AutoBossSeconds = 0.0;
	float AutoBossMaxDt = 0.f;
#endif

	UPROPERTY()
	TObjectPtr<AFGDungeon> Dungeon;

	TArray<EFGPassive> PassivePool;
	TArray<EFGWeapon> WeaponsHandedOut;
	bool bFloorChangePending = false;

	/** Hard references so the cooker packages the engine shapes we build everything from. */
	UPROPERTY()
	TArray<TObjectPtr<UObject>> CookedAssets;
};
