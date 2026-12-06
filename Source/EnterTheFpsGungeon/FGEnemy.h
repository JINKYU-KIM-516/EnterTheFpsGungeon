#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "FGTypes.h"
#include "FGEnemy.generated.h"

class AFGCharacter;

UCLASS(Abstract)
class AFGEnemyBase : public ACharacter
{
	GENERATED_BODY()

public:
	AFGEnemyBase();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	virtual void TakeHit(float Damage);
	virtual void Die();
	virtual bool IsBoss() const { return false; }

	/** Set before FinishSpawning. */
	int32 Floor = 1;

	float MaxHP = 30.f;
	float HP = 30.f;
	bool bDead = false;

	UPROPERTY()
	TObjectPtr<USceneComponent> Visual;

protected:
	AFGCharacter* GetPlayer() const;
	void FireBullet(const FVector& From, const FVector& Direction);
	/** Where to aim so a bullet of the given speed meets the player, using the player's current velocity. */
	FVector PredictAim(const FVector& From, float Speed) const;
	FVector PlayerAimPoint() const;
	void FacePlayer();
	float BulletSpeed() const { return 750.f * (1.f + 0.12f * (Floor - 1)); }

	float HitFlash = 0.f;
	float Clock = 0.f;
	float LastShotSound = -1.f;
	FVector VisualBaseScale = FVector::OneVector;

	// Shared death animation: darken, topple sideways around Pivot (at the feet), sink and vanish.
	void StartTopple(USceneComponent* Pivot);
	void TickDeath(float DeltaSeconds);
	void DarkenModel(float Factor);
	TWeakObjectPtr<USceneComponent> TopplePivot;
	float DeathTime = -1.f;
	float FallSide = 1.f;
	int32 DarkStep = 0;
	TArray<TPair<TWeakObjectPtr<UStaticMeshComponent>, FLinearColor>> BodyColors;
};

/** Grunt / Marksman / Scatter / ScatterMarksman: keeps its distance and fires. */
UCLASS()
class AFGShooterEnemy : public AFGEnemyBase
{
	GENERATED_BODY()

public:
	AFGShooterEnemy();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Set before FinishSpawning. */
	EFGEnemyKind Kind = EFGEnemyKind::Grunt;

	virtual void Die() override;

private:
	void Shoot();

	UPROPERTY()
	TObjectPtr<USceneComponent> Tilt;

	TArray<TObjectPtr<USceneComponent>> Muzzles;
	bool bShotgun = false;
	bool bPredict = false;
	float FireCooldown = 1.5f;
	float FireAnim = -1.f;
	bool bShotThisAnim = false;
	const float FireAnimLength = 0.55f;
	const float MinRange = 450.f;
	const float MaxRange = 1100.f;
};

/** Rolls toward the player and explodes. Also explodes when shot down. */
UCLASS()
class AFGBomberEnemy : public AFGEnemyBase
{
	GENERATED_BODY()

public:
	AFGBomberEnemy();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void Die() override;

private:
	void Explode();

	UPROPERTY()
	TObjectPtr<USceneComponent> Roller;

	float Fuse = -1.f;
	float RollAngle = 0.f;
	bool bExploded = false;
	const float TriggerRange = 230.f;
	const float BlastRadius = 320.f;
	const float FuseTime = 0.45f;
};

/** One boss per floor. Patterns get added as floors go up. */
UCLASS()
class AFGBoss : public AFGEnemyBase
{
	GENERATED_BODY()

public:
	AFGBoss();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool IsBoss() const override { return true; }
	virtual void Die() override;

	FString BossName() const;

private:
	void StartPattern();
	void FireRing(int32 Count, float Offset);
	void FireFan(int32 Count, float Spread, bool bLead);

	UPROPERTY()
	TObjectPtr<USceneComponent> Tilt;

	TArray<TObjectPtr<USceneComponent>> Muzzles;
	float PatternDelay = 2.0f;
	int32 Pattern = -1;
	float PatternTime = 0.f;
	float StepTimer = 0.f;
	int32 Steps = 0;
	float SpiralAngle = 0.f;
	float StrafeSign = 1.f;
	float StrafeTimer = 2.f;
};
