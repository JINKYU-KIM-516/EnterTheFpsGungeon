#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "FGTypes.h"
#include "FGCharacter.generated.h"

class UCameraComponent;
class UInputAction;
class UInputMappingContext;
struct FInputActionValue;

/** First-person player. No body mesh, only a collision capsule and a gun in front of the camera. */
UCLASS()
class AFGCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AFGCharacter();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	bool IsDodging() const { return bDodging; }

	/** Called when an enemy bullet or explosion reaches the player. */
	void ReceiveHit();

	/** Consumables are picked up on touch. Returns false if the item can't be used now (full health). */
	bool TryCollect(EFGPickupType Type);

	void ApplyPassive(EFGPassive Passive);

	/** Removes every enemy bullet. */
	void DoBlank();

	void ShowToast(const FString& Text, float Seconds = 2.5f);

	/** Places the player at the top of a start room shaft for a new floor. */
	void TeleportForNewFloor(const FVector& Location);

	/** Used by the automated smoke test. */
	void SetFireHeld(bool bHeld) { bFireHeld = bHeld; }
	void DebugDodge(const FVector& Dir);
	/** True on the death or victory screen: the player can't look, move or shoot. */
	bool IsRunOver() const;

	// --- Weapons ---
	bool HasWeapon(EFGWeapon W) const;
	/** Adds a gun (if new) and switches to it. */
	void GiveWeapon(EFGWeapon W);
	void SelectWeapon(int32 Index);
	EFGWeapon CurrentWeapon() const { return Weapons.IsValidIndex(WeaponIndex) ? Weapons[WeaponIndex] : EFGWeapon::Pistol; }
	TArray<EFGWeapon> Weapons;
	/** Spare rounds for the held gun (-1 = unlimited). */
	int32 Reserve = -1;
	/** Ammo box: refills the held gun's spares by CurrentFraction and the others by OtherFraction of their maximum. */
	void RefillAmmo(float CurrentFraction, float OtherFraction);
	int32 WeaponIndex = 0;

	/** Debug: ignore all damage. */
	bool bGodMode = false;

	// --- Stats ---
	int32 MaxHealth = 6;
	int32 Health = 6;
	int32 Armor = 1;
	int32 Blanks = 2;
	int32 Keys = 2;

	int32 MagSize = 8;
	int32 Ammo = 8;
	bool bReloading = false;
	float ReloadTime = 1.1f;
	float ReloadTimer = 0.f;

	float BaseDamage = 10.f;
	float DamageMul = 1.f;
	float BossMul = 1.f;
	float BulletScale = 1.f;
	float BulletSpeedMul = 1.f;
	float MoveSpeedMul = 1.f;
	float EchoChance = 0.f;
	bool bPhoenix = false;

	TArray<EFGPassive> Passives;

	bool bDead = false;

	// --- Feedback for the HUD ---
	float HurtFlash = 0.f;
	float BlankFlash = 0.f;
	FString Toast;
	float ToastTimer = 0.f;
	FString FocusPrompt;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY()
	TObjectPtr<USceneComponent> GunRoot;

	UPROPERTY()
	TObjectPtr<USceneComponent> Muzzle;

private:
	void OnMove(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnFirePressed();
	void OnFireReleased();
	void OnDodge();
	void OnReload();
	void OnInteract();
	void OnBlank();
	void OnRestart();
	void OnMenu();
	void OnMenuClick();
	void OnNextWeapon();
	void OnWheel(const FInputActionValue& Value);
	void OnConsole();
	void BuildViewModels();

	void FireShot();
	void StartReload();
	void UpdateFocus();
	void RefreshMoveSpeed();
	void Die();

	bool bFireHeld = false;
	float FireInterval = 0.18f;
	TArray<int32> WeaponAmmo; // magazine contents per owned weapon
	TArray<int32> WeaponReserve; // spare rounds per owned weapon
	TMap<EFGWeapon, TObjectPtr<USceneComponent>> ViewModels;
	TMap<EFGWeapon, FVector> MuzzleOffsets;
	UPROPERTY()
	TObjectPtr<USceneComponent> RocketInTube;
	float FireTimer = 0.f;
	float GunKick = 0.f;
	FTimerHandle EchoTimer;

	bool bDodging = false;
	float DodgeTimer = 0.f;
	float DodgeCooldown = 0.f;
	FVector DodgeDir = FVector::ForwardVector;
	const float DodgeDuration = 0.35f;
	const float DodgeSpeed = 1600.f;
	const float WalkSpeed = 600.f;

	float HurtInvuln = 0.f;

	TWeakObjectPtr<AActor> Focus;

	UPROPERTY()
	TObjectPtr<UInputMappingContext> Mapping;
	UPROPERTY()
	TObjectPtr<UInputAction> MoveAction;
	UPROPERTY()
	TObjectPtr<UInputAction> LookAction;
	UPROPERTY()
	TObjectPtr<UInputAction> FireAction;
	UPROPERTY()
	TObjectPtr<UInputAction> DodgeAction;
	UPROPERTY()
	TObjectPtr<UInputAction> ReloadAction;
	UPROPERTY()
	TObjectPtr<UInputAction> InteractAction;
	UPROPERTY()
	TObjectPtr<UInputAction> BlankAction;
	UPROPERTY()
	TObjectPtr<UInputAction> RestartAction;
	UPROPERTY()
	TObjectPtr<UInputAction> MenuAction;
	UPROPERTY()
	TObjectPtr<UInputAction> MenuClickAction;
	UPROPERTY()
	TObjectPtr<UInputAction> NextWeaponAction;
	UPROPERTY()
	TObjectPtr<UInputAction> WheelAction;
	UPROPERTY()
	TObjectPtr<UInputAction> ConsoleAction;
};
