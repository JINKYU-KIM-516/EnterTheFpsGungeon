#include "FGCharacter.h"

#include "FGEffect.h"
#include "FGFx.h"
#include "FGGameMode.h"
#include "FGHUD.h"
#include "FGModels.h"
#include "FGSound.h"
#include "FGItems.h"
#include "FGProjectile.h"
#include "FGProjectilePool.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "TimerManager.h"

namespace
{
	UInputAction* MakeAction(UObject* Outer, const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* A = NewObject<UInputAction>(Outer, Name);
		A->ValueType = Type;
		return A;
	}

	void AddNegate(UInputMappingContext* Ctx, FEnhancedActionKeyMapping& M, bool bX, bool bY)
	{
		UInputModifierNegate* N = NewObject<UInputModifierNegate>(Ctx);
		N->bX = bX;
		N->bY = bY;
		N->bZ = false;
		M.Modifiers.Add(N);
	}

	void AddSwizzle(UInputMappingContext* Ctx, FEnhancedActionKeyMapping& M)
	{
		UInputModifierSwizzleAxis* S = NewObject<UInputModifierSwizzleAxis>(Ctx);
		S->Order = EInputAxisSwizzle::YXZ;
		M.Modifiers.Add(S);
	}
}

AFGCharacter::AFGCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	GetCapsuleComponent()->InitCapsuleSize(34.f, 88.f);

	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = WalkSpeed;
	Move->MaxAcceleration = 4096.f;
	Move->BrakingDecelerationWalking = 4096.f;
	Move->GroundFriction = 10.f;
	Move->bOrientRotationToMovement = false;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->SetRelativeLocation(FVector(0.f, 0.f, 64.f));
	Camera->bUsePawnControlRotation = true;
	Camera->SetFieldOfView(95.f);

	GunRoot = CreateDefaultSubobject<USceneComponent>(TEXT("GunRoot"));
	GunRoot->SetupAttachment(Camera);
	GunRoot->SetRelativeLocation(FVector(38.f, 16.f, -16.f));
	GunRoot->SetRelativeScale3D(FVector(0.55f));

	Muzzle = CreateDefaultSubobject<USceneComponent>(TEXT("Muzzle"));
	Muzzle->SetupAttachment(GunRoot);
	Muzzle->SetRelativeLocation(FVector(30.f, 0.f, 3.f));
}

void AFGCharacter::BeginPlay()
{
	Super::BeginPlay();

	// Gun models for every weapon; only the held one is visible. Start with the pistol.
	BuildViewModels();
	Weapons = { EFGWeapon::Pistol };
	WeaponAmmo = { FG::WeaponStats(EFGWeapon::Pistol).MagSize };
	WeaponReserve = { FG::WeaponStats(EFGWeapon::Pistol).MaxReserve };
	WeaponIndex = 0;
	Ammo = WeaponAmmo[0];
	Reserve = WeaponReserve[0];
	SelectWeapon(0);
	ToastTimer = 0.f;

	Health = MaxHealth;
	RefreshMoveSpeed();
}

void AFGCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	Mapping = NewObject<UInputMappingContext>(this, TEXT("FG_Mapping"));
	MoveAction = MakeAction(this, TEXT("IA_Move"), EInputActionValueType::Axis2D);
	LookAction = MakeAction(this, TEXT("IA_Look"), EInputActionValueType::Axis2D);
	FireAction = MakeAction(this, TEXT("IA_Fire"), EInputActionValueType::Boolean);
	DodgeAction = MakeAction(this, TEXT("IA_Dodge"), EInputActionValueType::Boolean);
	ReloadAction = MakeAction(this, TEXT("IA_Reload"), EInputActionValueType::Boolean);
	InteractAction = MakeAction(this, TEXT("IA_Interact"), EInputActionValueType::Boolean);
	BlankAction = MakeAction(this, TEXT("IA_Blank"), EInputActionValueType::Boolean);
	RestartAction = MakeAction(this, TEXT("IA_Restart"), EInputActionValueType::Boolean);

	// WASD -> 2D axis (X = right, Y = forward)
	{ FEnhancedActionKeyMapping& M = Mapping->MapKey(MoveAction, EKeys::W); AddSwizzle(Mapping, M); }
	{ FEnhancedActionKeyMapping& M = Mapping->MapKey(MoveAction, EKeys::S); AddSwizzle(Mapping, M); AddNegate(Mapping, M, true, true); }
	{ FEnhancedActionKeyMapping& M = Mapping->MapKey(MoveAction, EKeys::A); AddNegate(Mapping, M, true, false); }
	Mapping->MapKey(MoveAction, EKeys::D);
	{ FEnhancedActionKeyMapping& M = Mapping->MapKey(LookAction, EKeys::Mouse2D); AddNegate(Mapping, M, false, true); }
	Mapping->MapKey(FireAction, EKeys::LeftMouseButton);
	Mapping->MapKey(DodgeAction, EKeys::RightMouseButton);
	Mapping->MapKey(ReloadAction, EKeys::R);
	Mapping->MapKey(InteractAction, EKeys::E);
	Mapping->MapKey(BlankAction, EKeys::Q);
	Mapping->MapKey(RestartAction, EKeys::Enter);

	// Pause menu: these two also work while the game is paused.
	MenuAction = MakeAction(this, TEXT("IA_Menu"), EInputActionValueType::Boolean);
	MenuAction->bTriggerWhenPaused = true;
	MenuClickAction = MakeAction(this, TEXT("IA_MenuClick"), EInputActionValueType::Boolean);
	MenuClickAction->bTriggerWhenPaused = true;
	Mapping->MapKey(MenuAction, EKeys::Escape);
	Mapping->MapKey(MenuClickAction, EKeys::LeftMouseButton);

	// Weapon switching: Ctrl cycles, mouse wheel goes up/down the list.
	NextWeaponAction = MakeAction(this, TEXT("IA_NextWeapon"), EInputActionValueType::Boolean);
	WheelAction = MakeAction(this, TEXT("IA_Wheel"), EInputActionValueType::Axis1D);
	Mapping->MapKey(NextWeaponAction, EKeys::LeftControl);
	Mapping->MapKey(NextWeaponAction, EKeys::RightControl);
	Mapping->MapKey(WheelAction, EKeys::MouseWheelAxis);

	// Debug console on the ` key (works while paused).
	ConsoleAction = MakeAction(this, TEXT("IA_Console"), EInputActionValueType::Boolean);
	ConsoleAction->bTriggerWhenPaused = true;
	Mapping->MapKey(ConsoleAction, EKeys::Tilde);

	if (UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AFGCharacter::OnMove);
		Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AFGCharacter::OnLook);
		Input->BindAction(FireAction, ETriggerEvent::Started, this, &AFGCharacter::OnFirePressed);
		Input->BindAction(FireAction, ETriggerEvent::Completed, this, &AFGCharacter::OnFireReleased);
		Input->BindAction(DodgeAction, ETriggerEvent::Started, this, &AFGCharacter::OnDodge);
		Input->BindAction(ReloadAction, ETriggerEvent::Started, this, &AFGCharacter::OnReload);
		Input->BindAction(InteractAction, ETriggerEvent::Started, this, &AFGCharacter::OnInteract);
		Input->BindAction(BlankAction, ETriggerEvent::Started, this, &AFGCharacter::OnBlank);
		Input->BindAction(RestartAction, ETriggerEvent::Started, this, &AFGCharacter::OnRestart);
		Input->BindAction(MenuAction, ETriggerEvent::Started, this, &AFGCharacter::OnMenu);
		Input->BindAction(MenuClickAction, ETriggerEvent::Started, this, &AFGCharacter::OnMenuClick);
		Input->BindAction(NextWeaponAction, ETriggerEvent::Started, this, &AFGCharacter::OnNextWeapon);
		Input->BindAction(WheelAction, ETriggerEvent::Triggered, this, &AFGCharacter::OnWheel);
		Input->BindAction(ConsoleAction, ETriggerEvent::Started, this, &AFGCharacter::OnConsole);
	}

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* Sub = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				Sub->ClearAllMappings();
				Sub->AddMappingContext(Mapping, 0);
			}
		}
	}
}

void AFGCharacter::OnMove(const FInputActionValue& Value)
{
	if (bDead || bDodging || IsRunOver())
	{
		return;
	}
	const FVector2D Axis = Value.Get<FVector2D>();
	AddMovementInput(GetActorForwardVector(), Axis.Y);
	AddMovementInput(GetActorRightVector(), Axis.X);
}

void AFGCharacter::OnLook(const FInputActionValue& Value)
{
	// No looking around on the death / victory screen.
	if (bDead || IsRunOver())
	{
		return;
	}
	const FVector2D Axis = Value.Get<FVector2D>() * FGSettings::Sensitivity;
	AddControllerYawInput(Axis.X);
	AddControllerPitchInput(Axis.Y);
}

void AFGCharacter::OnMenu()
{
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (AFGHUD* Hud = PC->GetHUD<AFGHUD>())
		{
			bFireHeld = false;
			Hud->ToggleMenu();
		}
	}
}

void AFGCharacter::OnMenuClick()
{
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (AFGHUD* Hud = PC->GetHUD<AFGHUD>())
		{
			if (Hud->IsMenuOpen())
			{
				Hud->HandleMenuClick();
				bFireHeld = false;
			}
		}
	}
}

void AFGCharacter::OnFirePressed() { bFireHeld = true; }
void AFGCharacter::OnFireReleased() { bFireHeld = false; }

void AFGCharacter::OnDodge()
{
	if (bDead || bDodging || DodgeCooldown > 0.f || IsRunOver())
	{
		return;
	}
	FVector Dir = GetLastMovementInputVector();
	Dir.Z = 0.f;
	if (Dir.IsNearlyZero())
	{
		Dir = GetCharacterMovement()->Velocity;
		Dir.Z = 0.f;
	}
	if (Dir.IsNearlyZero())
	{
		Dir = GetActorForwardVector();
	}
	DodgeDir = Dir.GetSafeNormal();
	bDodging = true;
	DodgeTimer = DodgeDuration;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = DodgeSpeed;
	Move->MaxAcceleration = 100000.f;
	Move->Velocity = DodgeDir * DodgeSpeed;
	FGSound::Play(this, EFGSound::Dodge, 0.8f);
}

void AFGCharacter::OnReload()
{
	if (!bDead && !bReloading && Ammo < MagSize && Reserve != 0)
	{
		StartReload();
	}
}

void AFGCharacter::StartReload()
{
	if (Reserve == 0)
	{
		ShowToast(TEXT("Out of ammo"), 1.2f);
		FireTimer = FMath::Max(FireTimer, 0.4f);
		return;
	}
	bReloading = true;
	ReloadTimer = ReloadTime;
}

void AFGCharacter::RefillAmmo(float CurrentFraction, float OtherFraction)
{
	if (WeaponReserve.IsValidIndex(WeaponIndex))
	{
		WeaponReserve[WeaponIndex] = Reserve;
	}
	for (int32 i = 0; i < Weapons.Num(); ++i)
	{
		const int32 Max = FG::WeaponStats(Weapons[i]).MaxReserve;
		if (Max < 0 || !WeaponReserve.IsValidIndex(i))
		{
			continue; // unlimited
		}
		const float Fraction = i == WeaponIndex ? CurrentFraction : OtherFraction;
		WeaponReserve[i] = FMath::Min(Max, WeaponReserve[i] + FMath::CeilToInt(Max * Fraction));
	}
	if (WeaponReserve.IsValidIndex(WeaponIndex))
	{
		Reserve = WeaponReserve[WeaponIndex];
	}
}

void AFGCharacter::OnInteract()
{
	if (bDead || !Focus.IsValid())
	{
		return;
	}
	if (AFGChest* Chest = Cast<AFGChest>(Focus.Get()))
	{
		if (Chest->bOpened)
		{
			return;
		}
		if (Keys <= 0)
		{
			ShowToast(TEXT("You need a key"));
			return;
		}
		Keys--;
		Chest->Open();
	}
	else if (AFGPassivePickup* Item = Cast<AFGPassivePickup>(Focus.Get()))
	{
		ApplyPassive(Item->Passive);
		Item->Destroy();
	}
	else if (AFGPickup* Box = Cast<AFGPickup>(Focus.Get()))
	{
		// Ammo box: held gun 100%, every other gun 50% of its maximum spare rounds.
		RefillAmmo(1.f, 0.5f);
		ShowToast(TEXT("Ammo refilled"), 1.5f);
		FGFx::Impact(GetWorld(), Box->GetActorLocation(), FLinearColor(1.f, 0.85f, 0.4f), 2.f);
		Box->Destroy();
	}
	else if (AFGWeaponPickup* Gun = Cast<AFGWeaponPickup>(Focus.Get()))
	{
		GiveWeapon(Gun->Weapon);
		Gun->Destroy();
	}
	Focus.Reset();
}

void AFGCharacter::OnBlank()
{
	if (bDead || Blanks <= 0)
	{
		return;
	}
	Blanks--;
	DoBlank();
}

void AFGCharacter::OnRestart()
{
	if (AFGGameMode* GM = GetWorld()->GetAuthGameMode<AFGGameMode>())
	{
		if (GM->bGameOver || GM->bVictory)
		{
			GM->RestartRun();
		}
	}
}

void AFGCharacter::DoBlank()
{
	if (UFGProjectilePool* Pool = UFGProjectilePool::Get(this))
	{
		// Every enemy bullet in flight goes back to the pool.
		Pool->ReleaseAll([this](AFGProjectile* B)
		{
			if (!B->bEnemy)
			{
				return false;
			}
			AFGEffect::Spawn(GetWorld(), B->GetActorLocation(), FLinearColor(0.6f, 0.9f, 1.f), 20.f, 50.f, 0.25f);
			return true;
		});
	}
	BlankFlash = 0.5f;
}

void AFGCharacter::ReceiveHit()
{
	if (bDead || bDodging || HurtInvuln > 0.f || bGodMode)
	{
		return;
	}
	HurtInvuln = 1.0f;
	HurtFlash = 0.4f;
	FGSound::Play(this, EFGSound::Hurt, 0.9f);

	if (Armor > 0)
	{
		Armor--;
		DoBlank();
		ShowToast(TEXT("Armor broke!"), 1.5f);
		return;
	}

	Health--;
	if (Health <= 0)
	{
		if (bPhoenix)
		{
			bPhoenix = false;
			Passives.Remove(EFGPassive::PhoenixEmber);
			Health = MaxHealth;
			DoBlank();
			ShowToast(TEXT("Phoenix Ember saved you!"), 3.f);
			return;
		}
		Health = 0;
		Die();
	}
}

void AFGCharacter::Die()
{
	bDead = true;
	bFireHeld = false;
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	if (AFGGameMode* GM = GetWorld()->GetAuthGameMode<AFGGameMode>())
	{
		GM->OnPlayerDied();
	}
}

bool AFGCharacter::TryCollect(EFGPickupType Type)
{
	if (bDead)
	{
		return false;
	}
	switch (Type)
	{
	case EFGPickupType::Heart:
		if (Health >= MaxHealth)
		{
			return false;
		}
		Health = FMath::Min(MaxHealth, Health + 2);
		break;
	case EFGPickupType::Blank:
		Blanks++;
		break;
	case EFGPickupType::Armor:
		Armor++;
		break;
	case EFGPickupType::Key:
		Keys++;
		break;
	case EFGPickupType::Ammo:
		RefillAmmo(1.f, 0.5f);
		break;
	}
	ShowToast(FString::Printf(TEXT("+1 %s"), *FG::PickupName(Type)), 1.5f);
	return true;
}

void AFGCharacter::ApplyPassive(EFGPassive P)
{
	Passives.Add(P);
	switch (P)
	{
	case EFGPassive::VitalCore:
		MaxHealth += 2;
		Health += 2;
		break;
	case EFGPassive::HonedRounds:
		DamageMul *= 1.25f;
		break;
	case EFGPassive::LethalRounds:
		DamageMul *= 1.5f;
		break;
	case EFGPassive::LeadSlugs:
		DamageMul *= 1.25f;
		BulletScale *= 1.25f;
		BulletSpeedMul *= 0.75f;
		break;
	case EFGPassive::TitanBreaker:
		BossMul *= 2.f;
		break;
	case EFGPassive::SilverRounds:
		DamageMul *= 1.25f;
		BossMul *= 1.5f;
		break;
	case EFGPassive::PhoenixEmber:
		bPhoenix = true;
		break;
	case EFGPassive::IronHeart:
		MaxHealth += 2;
		DamageMul *= 1.25f;
		MoveSpeedMul *= 1.2f;
		Health = MaxHealth;
		break;
	case EFGPassive::EchoRounds:
		EchoChance = 1.f - (1.f - EchoChance) * 0.75f;
		break;
	default:
		break;
	}
	RefreshMoveSpeed();
	ShowToast(FString::Printf(TEXT("%s: %s"), *FG::PassiveName(P), *FG::PassiveDesc(P)), 3.5f);
}

void AFGCharacter::RefreshMoveSpeed()
{
	if (!bDodging)
	{
		GetCharacterMovement()->MaxWalkSpeed = WalkSpeed * MoveSpeedMul;
	}
}

void AFGCharacter::ShowToast(const FString& Text, float Seconds)
{
	Toast = Text;
	ToastTimer = Seconds;
}

void AFGCharacter::TeleportForNewFloor(const FVector& Location)
{
	SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	bDodging = false;
	RefreshMoveSpeed();
}

void AFGCharacter::FireShot()
{
	UWorld* World = GetWorld();
	const FVector CamLoc = Camera->GetComponentLocation();
	const FVector CamDir = Camera->GetForwardVector();

	FVector Target = CamLoc + CamDir * 20000.f;
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(FGAim), false, this);
	if (World->LineTraceSingleByChannel(Hit, CamLoc, Target, ECC_Visibility, Query))
	{
		Target = Hit.ImpactPoint;
	}

	FVector From = Muzzle->GetComponentLocation();
	// If the muzzle pokes through a wall, shoot from the camera instead.
	if (World->LineTraceTestByChannel(CamLoc, From, ECC_Visibility, Query))
	{
		From = CamLoc + CamDir * 10.f;
	}
	FVector Dir = (Target - From).GetSafeNormal();
	if ((Target - CamLoc).Size() < 80.f)
	{
		Dir = CamDir;
	}

	const EFGWeapon W = CurrentWeapon();
	const FFGWeaponStats& Stats = FG::WeaponStats(W);
	// One bullet per pellet (the shotgun fires a spread of them).
	for (int32 Pellet = 0; Pellet < FMath::Max(1, Stats.Pellets); ++Pellet)
	{
		const FVector ShotDir = Stats.Spread > 0.f ? FMath::VRandCone(Dir, FMath::DegreesToRadians(Stats.Spread)) : Dir;
		AFGProjectile* P = AFGProjectile::Fire(World, this, false, From, ShotDir * Stats.BulletSpeed * BulletSpeedMul,
			Stats.BulletRadius * BulletScale, Stats.Damage * DamageMul, BossMul);
		if (P)
		{
			P->PierceLeft = Stats.Pierce;
			P->Life = W == EFGWeapon::Shotgun ? 0.45f : P->Life; // pellets lose effect at range
			if (Stats.bRocket)
			{
				P->MakeRocket(Stats.BlastRadius);
			}
		}
	}
	FGFx::MuzzleFlash(World, Muzzle->GetComponentLocation(), Dir,
		Stats.bRocket ? 2.2f : (W == EFGWeapon::SMG ? 0.7f : (W == EFGWeapon::Shotgun ? 1.8f : 1.f)));
	GunKick = (W == EFGWeapon::Bazooka || W == EFGWeapon::Sniper || W == EFGWeapon::Shotgun) ? 2.2f : (W == EFGWeapon::SMG ? 0.6f : 1.f);
	FGSound::Play(this, Stats.bRocket ? EFGSound::EnemyShot : EFGSound::Shot,
		W == EFGWeapon::SMG ? 0.4f : (W == EFGWeapon::Pistol ? 0.55f : 0.8f));
}

bool AFGCharacter::HasWeapon(EFGWeapon W) const
{
	return Weapons.Contains(W);
}

void AFGCharacter::GiveWeapon(EFGWeapon W)
{
	int32 Index = Weapons.Find(W);
	if (Index == INDEX_NONE)
	{
		Index = Weapons.Add(W);
		WeaponAmmo.Add(FG::WeaponStats(W).MagSize);
		WeaponReserve.Add(FG::WeaponStats(W).MaxReserve); // a new gun comes fully stocked
	}
	SelectWeapon(Index);
}

void AFGCharacter::SelectWeapon(int32 Index)
{
	if (!Weapons.IsValidIndex(Index))
	{
		return;
	}
	if (WeaponAmmo.IsValidIndex(WeaponIndex))
	{
		WeaponAmmo[WeaponIndex] = Ammo; // keep what was left in the old gun
	}
	if (WeaponReserve.IsValidIndex(WeaponIndex))
	{
		WeaponReserve[WeaponIndex] = Reserve;
	}
	WeaponIndex = Index;
	const EFGWeapon W = Weapons[Index];
	const FFGWeaponStats& Stats = FG::WeaponStats(W);
	MagSize = Stats.MagSize;
	ReloadTime = Stats.ReloadTime;
	FireInterval = Stats.FireInterval;
	Ammo = WeaponAmmo[Index];
	Reserve = WeaponReserve.IsValidIndex(Index) ? WeaponReserve[Index] : -1;
	bReloading = false;
	FireTimer = FMath::Max(FireTimer, 0.25f);
	for (const TPair<EFGWeapon, TObjectPtr<USceneComponent>>& Pair : ViewModels)
	{
		if (Pair.Value)
		{
			Pair.Value->SetVisibility(Pair.Key == W, true);
		}
	}
	if (const FVector* Offset = MuzzleOffsets.Find(W))
	{
		Muzzle->SetRelativeLocation(*Offset);
	}
	GetWorldTimerManager().ClearTimer(EchoTimer);
	ShowToast(FG::WeaponName(W), 1.2f);
}

void AFGCharacter::BuildViewModels()
{
	for (int32 i = 0; i < static_cast<int32>(EFGWeapon::Count); ++i)
	{
		const EFGWeapon W = static_cast<EFGWeapon>(i);
		USceneComponent* Root = NewObject<USceneComponent>(this);
		Root->SetupAttachment(GunRoot);
		Root->RegisterComponent();
		AddInstanceComponent(Root);
		const FVector MuzzleAt = FG::BuildWeaponModel(this, Root, W);
		if (W == EFGWeapon::Bazooka)
		{
			// The loaded rocket pokes out of the tube.
			RocketInTube = NewObject<USceneComponent>(this);
			RocketInTube->SetupAttachment(Root);
			RocketInTube->SetRelativeLocation(MuzzleAt - FVector(6.f, 0.f, 0.f));
			RocketInTube->RegisterComponent();
			AddInstanceComponent(RocketInTube);
			FGModels::Rocket(this, RocketInTube, 30.f);
		}
		// Big guns are drawn a little smaller so they don't fill the screen.
		const float ModelScale = W == EFGWeapon::Bazooka ? 0.72f : (W == EFGWeapon::Sniper ? 0.85f : 1.f);
		Root->SetRelativeScale3D(FVector(ModelScale));
		Root->SetVisibility(false, true);
		ViewModels.Add(W, Root);
		MuzzleOffsets.Add(W, MuzzleAt * ModelScale);
	}
}

void AFGCharacter::OnNextWeapon()
{
	if (!bDead && Weapons.Num() > 1)
	{
		SelectWeapon((WeaponIndex + 1) % Weapons.Num());
	}
}

void AFGCharacter::OnWheel(const FInputActionValue& Value)
{
	const float V = Value.Get<float>();
	if (bDead || Weapons.Num() < 2 || FMath::IsNearlyZero(V))
	{
		return;
	}
	const int32 Step = V > 0.f ? 1 : -1;
	SelectWeapon((WeaponIndex + Step + Weapons.Num()) % Weapons.Num());
}

void AFGCharacter::OnConsole()
{
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (AFGHUD* Hud = PC->GetHUD<AFGHUD>())
		{
			bFireHeld = false;
			Hud->ToggleConsole();
		}
	}
}

void AFGCharacter::UpdateFocus()
{
	Focus.Reset();
	FocusPrompt.Reset();
	if (bDead)
	{
		return;
	}
	const FVector Me = GetActorLocation();
	float Best = 230.f;
	for (TActorIterator<AFGChest> It(GetWorld()); It; ++It)
	{
		if (It->bOpened)
		{
			continue;
		}
		const float D = FVector::Dist2D(Me, It->GetActorLocation());
		if (D < Best)
		{
			Best = D;
			Focus = *It;
			FocusPrompt = Keys > 0 ? TEXT("[E] Open chest (uses 1 key)") : TEXT("Locked chest - you need a key");
		}
	}
	for (TActorIterator<AFGPassivePickup> It(GetWorld()); It; ++It)
	{
		const float D = FVector::Dist2D(Me, It->GetActorLocation());
		if (D < Best)
		{
			Best = D;
			Focus = *It;
			FocusPrompt = FString::Printf(TEXT("[E] Take %s - %s"), *FG::PassiveName(It->Passive), *FG::PassiveDesc(It->Passive));
		}
	}
	for (TActorIterator<AFGPickup> It(GetWorld()); It; ++It)
	{
		if (It->Type != EFGPickupType::Ammo)
		{
			continue;
		}
		const float D = FVector::Dist2D(Me, It->GetActorLocation());
		if (D < Best)
		{
			Best = D;
			Focus = *It;
			FocusPrompt = TEXT("[E] Take Ammo Box - refills your guns");
		}
	}
	for (TActorIterator<AFGWeaponPickup> It(GetWorld()); It; ++It)
	{
		const float D = FVector::Dist2D(Me, It->GetActorLocation());
		if (D < Best)
		{
			Best = D;
			Focus = *It;
			FocusPrompt = FString::Printf(TEXT("[E] Take %s"), *FG::WeaponName(It->Weapon));
		}
	}
}

void AFGCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	HurtInvuln = FMath::Max(0.f, HurtInvuln - DeltaSeconds);
	HurtFlash = FMath::Max(0.f, HurtFlash - DeltaSeconds);
	BlankFlash = FMath::Max(0.f, BlankFlash - DeltaSeconds);
	ToastTimer = FMath::Max(0.f, ToastTimer - DeltaSeconds);
	DodgeCooldown = FMath::Max(0.f, DodgeCooldown - DeltaSeconds);
	FireTimer -= DeltaSeconds;

	if (bDodging)
	{
		AddMovementInput(DodgeDir, 1.f);
		DodgeTimer -= DeltaSeconds;
		if (DodgeTimer <= 0.f)
		{
			bDodging = false;
			DodgeCooldown = 0.2f;
			GetCharacterMovement()->MaxAcceleration = 4096.f;
			RefreshMoveSpeed();
		}
	}

	if (bReloading)
	{
		ReloadTimer -= DeltaSeconds;
		if (ReloadTimer <= 0.f)
		{
			bReloading = false;
			// Top up the magazine from the spare rounds (the pistol has unlimited spares).
			const int32 Need = MagSize - Ammo;
			const int32 Take = Reserve < 0 ? Need : FMath::Min(Need, Reserve);
			Ammo += Take;
			if (Reserve >= 0)
			{
				Reserve -= Take;
			}
		}
	}

	if (bFireHeld && !bDead && !IsRunOver() && !bReloading && FireTimer <= 0.f)
	{
		if (Ammo > 0)
		{
			FireShot();
			Ammo--;
			FireTimer = FireInterval;
			if (EchoChance > 0.f && FMath::FRand() < EchoChance)
			{
				GetWorldTimerManager().SetTimer(EchoTimer, this, &AFGCharacter::FireShot, 0.07f, false);
			}
			if (Ammo == 0 && Reserve != 0)
			{
				StartReload();
			}
		}
		else
		{
			StartReload(); // says "Out of ammo" when there is nothing left
		}
	}

	// Gun recoil and reload animation
	GunKick = FMath::FInterpTo(GunKick, 0.f, DeltaSeconds, 14.f);
	const float ReloadDip = bReloading ? FMath::Sin(PI * (1.f - ReloadTimer / ReloadTime)) : 0.f;
	GunRoot->SetRelativeLocation(FVector(30.f - GunKick * 4.f, 13.f, -13.f - ReloadDip * 8.f));
	GunRoot->SetRelativeRotation(FRotator(GunKick * 8.f - ReloadDip * 30.f, 0.f, ReloadDip * 25.f));
	if (RocketInTube)
	{
		RocketInTube->SetVisibility(CurrentWeapon() == EFGWeapon::Bazooka && Ammo > 0, true);
	}

	UpdateFocus();

	// Safety net: fell out of the world somehow.
	if (!bDead && GetActorLocation().Z < -3000.f)
	{
		if (AFGGameMode* GM = GetWorld()->GetAuthGameMode<AFGGameMode>())
		{
			GM->RescuePlayer(this);
		}
	}
}

void AFGCharacter::DebugDodge(const FVector& Dir)
{
	SetActorRotation(Dir.Rotation());
	GetCharacterMovement()->StopMovementImmediately();
	DodgeCooldown = 0.f;
	OnDodge();
}

bool AFGCharacter::IsRunOver() const
{
	const AFGGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFGGameMode>() : nullptr;
	return GM && (GM->bGameOver || GM->bVictory);
}
