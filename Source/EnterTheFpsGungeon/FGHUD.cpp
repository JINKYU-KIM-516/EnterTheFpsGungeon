#include "FGHUD.h"

#include "FGCharacter.h"
#include "FGEnemy.h"
#include "FGGameMode.h"
#include "FGProjectilePool.h"
#include "FGRoom.h"
#include "FGSound.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "TimerManager.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"

// ---------------------------------------------------------------------------
// Icon generation: shapes are rasterised with 4x4 supersampling, a dark outline and a soft top highlight.
// ---------------------------------------------------------------------------

namespace
{
	using FInside = TFunction<bool(float U, float V)>;

	bool InHeart(float U, float V)
	{
		const float X = (U - 0.5f) * 2.45f;
		const float Y = (0.5f - V) * 2.45f + 0.12f;
		const float A = X * X + Y * Y - 1.f;
		return A * A * A - X * X * Y * Y * Y <= 0.f;
	}

	bool InShield(float U, float V)
	{
		// Square top half, rounded bottom half (half-ellipse).
		const float HalfW = 0.36f;
		const float Top = 0.08f;
		const float Mid = 0.5f;
		const float Bottom = 0.94f;
		if (V < Top || V > Bottom) return false;
		const float X = U - 0.5f;
		if (V <= Mid) return FMath::Abs(X) <= HalfW;
		const float Ey = (V - Mid) / (Bottom - Mid);
		return (X / HalfW) * (X / HalfW) + Ey * Ey <= 1.f;
	}

	bool InShieldEmblem(float U, float V)
	{
		// Inner shield panel (the yellow part).
		return InShield(0.5f + (U - 0.5f) / 0.62f, 0.5f + (V - 0.5f) / 0.66f);
	}

	bool InChest(float U, float V)
	{
		if (U < 0.12f || U > 0.88f) return false;
		if (V >= 0.42f && V <= 0.86f) return true;                       // box
		const float Ex = (U - 0.5f) / 0.38f, Ey = (V - 0.42f) / 0.26f;      // domed lid
		return V < 0.42f && Ex * Ex + Ey * Ey <= 1.f;
	}

	bool InChestBand(float U, float V)
	{
		return (V >= 0.39f && V <= 0.47f) || (FMath::Abs(U - 0.5f) <= 0.07f && V >= 0.4f && V <= 0.62f);
	}

	bool InSkull(float U, float V)
	{
		const FVector2D P(U, V);
		const bool bHead = FVector2D::Distance(P, FVector2D(0.5f, 0.42f)) <= 0.33f;
		const bool bJaw = U >= 0.32f && U <= 0.68f && V >= 0.55f && V <= 0.88f;
		if (!bHead && !bJaw) return false;
		// Eye sockets and nose are holes.
		if (FVector2D::Distance(P, FVector2D(0.38f, 0.45f)) <= 0.085f) return false;
		if (FVector2D::Distance(P, FVector2D(0.62f, 0.45f)) <= 0.085f) return false;
		if (V >= 0.57f && V <= 0.67f && FMath::Abs(U - 0.5f) <= (V - 0.57f) * 0.5f + 0.01f) return false;
		// Teeth gaps
		if (V >= 0.76f && V <= 0.88f && (FMath::Abs(U - 0.43f) <= 0.012f || FMath::Abs(U - 0.57f) <= 0.012f || FMath::Abs(U - 0.5f) <= 0.012f)) return false;
		return true;
	}

	bool InBlank(float U, float V)
	{
		// Straight body with a round top (matches the reference icon).
		const float R = 0.22f;
		const float Cy = 0.08f + R;
		if (FMath::Abs(U - 0.5f) <= R && V >= Cy && V <= 0.92f) return true;
		return FVector2D::Distance(FVector2D(U, V), FVector2D(0.5f, Cy)) <= R;
	}

	bool InKey(float U, float V)
	{
		const float D = FVector2D::Distance(FVector2D(U, V), FVector2D(0.27f, 0.5f));
		if (D <= 0.23f && D >= 0.09f) return true;
		if (U >= 0.45f && U <= 0.95f && V >= 0.41f && V <= 0.59f) return true;
		if (U >= 0.7f && U <= 0.79f && V >= 0.59f && V <= 0.76f) return true;
		if (U >= 0.85f && U <= 0.95f && V >= 0.59f && V <= 0.8f) return true;
		return false;
	}

	UTexture2D* MakeIcon(const FInside& Shape, const FColor& Fill, const FInside& Accent = nullptr, const FColor& AccentColor = FColor::White)
	{
		const int32 Size = 64;
		const int32 SS = 4;
		const float Outline = 0.05f;
		UTexture2D* Tex = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
		if (!Tex)
		{
			return nullptr;
		}
		Tex->SRGB = true;
		Tex->Filter = TF_Bilinear;
		Tex->AddressX = TA_Clamp;
		Tex->AddressY = TA_Clamp;

		TArray<FColor> Pixels;
		Pixels.SetNumZeroed(Size * Size);
		const FVector2D Off[8] = { {1,0},{-1,0},{0,1},{0,-1},{0.7f,0.7f},{-0.7f,0.7f},{0.7f,-0.7f},{-0.7f,-0.7f} };
		for (int32 y = 0; y < Size; ++y)
		{
			for (int32 x = 0; x < Size; ++x)
			{
				float Cover = 0.f, Inner = 0.f, Acc = 0.f;
				for (int32 sy = 0; sy < SS; ++sy)
				{
					for (int32 sx = 0; sx < SS; ++sx)
					{
						const float U = (x + (sx + 0.5f) / SS) / Size;
						const float V = (y + (sy + 0.5f) / SS) / Size;
						if (!Shape(U, V)) continue;
						Cover += 1.f;
						bool bInner = true;
						for (const FVector2D& O : Off)
						{
							if (!Shape(U + O.X * Outline, V + O.Y * Outline)) { bInner = false; break; }
						}
						if (bInner)
						{
							Inner += 1.f;
							if (Accent && Accent(U, V)) Acc += 1.f;
						}
					}
				}
				const float N = float(SS * SS);
				Cover /= N; Inner /= N; Acc /= N;
				if (Cover <= 0.f) continue;

				const FLinearColor Dark = FLinearColor(Fill) * 0.3f;
				FLinearColor Body = FLinearColor(Fill) * (1.15f - 0.35f * (float(y) / Size)); // lighter at the top
				if (Accent)
				{
					Body = FMath::Lerp(Body, FLinearColor(AccentColor), Inner > 0.f ? Acc / Inner : 0.f);
				}
				const float InnerW = Cover > 0.f ? Inner / Cover : 0.f;
				FLinearColor C = FMath::Lerp(Dark, Body, InnerW);
				C.A = Cover;
				Pixels[y * Size + x] = C.ToFColor(true);
			}
		}

		FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
		Mip.BulkData.Unlock();
		Tex->UpdateResource();
		return Tex;
	}
}

void AFGHUD::BeginPlay()
{
	Super::BeginPlay();
	FGSettings::Load();
	HeartFull = MakeIcon(InHeart, FColor(235, 40, 52));
	HeartEmpty = MakeIcon(InHeart, FColor(105, 105, 112));
	ShieldIcon = MakeIcon(InShield, FColor(40, 85, 230), InShieldEmblem, FColor(250, 205, 40));
	ChestIcon = MakeIcon(InChest, FColor(150, 88, 38), InChestBand, FColor(240, 195, 60));
	SkullIcon = MakeIcon(InSkull, FColor(225, 35, 35));
	BlankIcon = MakeIcon(InBlank, FColor(154, 216, 234));
	KeyIcon = MakeIcon(InKey, FColor(180, 180, 188));
}

// ---------------------------------------------------------------------------
// Drawing helpers
// ---------------------------------------------------------------------------

void AFGHUD::Icon(UTexture2D* Tex, float X, float Y, float Size)
{
	if (Tex)
	{
		DrawTexture(Tex, X, Y, Size, Size, 0.f, 0.f, 1.f, 1.f, FLinearColor::White, BLEND_Translucent);
	}
}

void AFGHUD::TextShadow(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale)
{
	UFont* Font = GEngine->GetLargeFont();
	DrawText(Text, FLinearColor(0, 0, 0, 0.8f * Color.A), X + 2.f, Y + 2.f, Font, Scale);
	DrawText(Text, Color, X, Y, Font, Scale);
}

void AFGHUD::TextCentered(const FString& Text, float CX, float Y, const FLinearColor& Color, float Scale)
{
	float W = 0.f, H = 0.f;
	GetTextSize(Text, W, H, GEngine->GetLargeFont(), Scale);
	TextShadow(Text, CX - W * 0.5f, Y, Color, Scale);
}

FVector2D AFGHUD::MousePos() const
{
	float X = -1.f, Y = -1.f;
	if (PlayerOwner)
	{
		PlayerOwner->GetMousePosition(X, Y);
	}
	return FVector2D(X, Y);
}

// ---------------------------------------------------------------------------
// Pause menu
// ---------------------------------------------------------------------------

void AFGHUD::ToggleMenu()
{
	if (bMenuOpen)
	{
		if (Page == EPage::Settings)
		{
			Page = EPage::Main;
			return;
		}
		CloseMenu();
	}
	else
	{
		OpenMenu();
	}
}

void AFGHUD::OpenMenu()
{
	bMenuOpen = true;
	Page = EPage::Main;
	UGameplayStatics::SetGamePaused(this, true);
	if (PlayerOwner)
	{
		PlayerOwner->bShowMouseCursor = true;
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
		PlayerOwner->SetInputMode(Mode);
	}
}

void AFGHUD::CloseMenu()
{
	bMenuOpen = false;
	Page = EPage::Main;
	UGameplayStatics::SetGamePaused(this, false);
	if (PlayerOwner)
	{
		PlayerOwner->bShowMouseCursor = false;
		PlayerOwner->SetInputMode(FInputModeGameOnly());
	}
}

void AFGHUD::HandleMenuClick()
{
	if (!bMenuOpen)
	{
		return;
	}
	const FVector2D M = MousePos();
	for (const FButton& B : Buttons)
	{
		if (M.X >= B.Pos.X && M.X <= B.Pos.X + B.Size.X && M.Y >= B.Pos.Y && M.Y <= B.Pos.Y + B.Size.Y)
		{
			OnButton(B.Id);
			return;
		}
	}
}

void AFGHUD::OnButton(EButton Id)
{
	switch (Id)
	{
	case EButton::Resume:
		CloseMenu();
		break;
	case EButton::Settings:
		Page = EPage::Settings;
		break;
	case EButton::Restart:
		CloseMenu();
		if (AFGGameMode* GM = GetWorld()->GetAuthGameMode<AFGGameMode>())
		{
			GM->RestartRun();
		}
		break;
	case EButton::Quit:
		UKismetSystemLibrary::QuitGame(this, PlayerOwner, EQuitPreference::Quit, false);
		break;
	case EButton::SensDown:
		FGSettings::Sensitivity = FMath::Clamp(FMath::RoundToFloat((FGSettings::Sensitivity - 0.1f) * 10.f) / 10.f, 0.2f, 3.f);
		FGSettings::Save();
		break;
	case EButton::SensUp:
		FGSettings::Sensitivity = FMath::Clamp(FMath::RoundToFloat((FGSettings::Sensitivity + 0.1f) * 10.f) / 10.f, 0.2f, 3.f);
		FGSettings::Save();
		break;
	case EButton::VolDown:
		FGSettings::Volume = FMath::Clamp(FMath::RoundToFloat((FGSettings::Volume - 0.1f) * 10.f) / 10.f, 0.f, 1.f);
		FGSettings::Save();
		break;
	case EButton::VolUp:
		FGSettings::Volume = FMath::Clamp(FMath::RoundToFloat((FGSettings::Volume + 0.1f) * 10.f) / 10.f, 0.f, 1.f);
		FGSettings::Save();
		break;
	case EButton::ToggleWindow:
		if (UGameUserSettings* S = GEngine ? GEngine->GetGameUserSettings() : nullptr)
		{
			const bool bWindowed = S->GetFullscreenMode() == EWindowMode::Windowed;
			S->SetFullscreenMode(bWindowed ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
			S->ApplySettings(false);
		}
		break;
	case EButton::Back:
		Page = EPage::Main;
		break;
	}
}

bool AFGHUD::Button(EButton Id, const FString& Label, float X, float Y, float W, float H)
{
	const FVector2D M = MousePos();
	const bool bHover = M.X >= X && M.X <= X + W && M.Y >= Y && M.Y <= Y + H;
	DrawRect(bHover ? FLinearColor(0.85f, 0.6f, 0.2f, 0.95f) : FLinearColor(0.12f, 0.12f, 0.14f, 0.95f), X, Y, W, H);
	DrawRect(FLinearColor(0.5f, 0.4f, 0.25f, 1.f), X, Y + H - 3.f * UiScale, W, 3.f * UiScale);
	float TW = 0.f, TH = 0.f;
	const float Scale = 1.25f * UiScale;
	GetTextSize(Label, TW, TH, GEngine->GetLargeFont(), Scale);
	TextShadow(Label, X + (W - TW) * 0.5f, Y + (H - TH) * 0.5f, bHover ? FLinearColor(0.08f, 0.05f, 0.02f) : FLinearColor::White, Scale);
	Buttons.Add({ Id, FVector2D(X, Y), FVector2D(W, H) });
	return bHover;
}

void AFGHUD::DrawMenu()
{
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	const float S = UiScale;
	Buttons.Reset();

	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), 0, 0, W, H);
	const float PW = 520.f * S;
	const float PX = (W - PW) * 0.5f;
	const float BW = 380.f * S;
	const float BH = 58.f * S;
	const float BX = (W - BW) * 0.5f;
	const float Gap = 18.f * S;

	if (Page == EPage::Main)
	{
		const float PH = 4 * BH + 3 * Gap + 170.f * S;
		const float PY = (H - PH) * 0.5f;
		DrawRect(FLinearColor(0.05f, 0.05f, 0.06f, 0.92f), PX, PY, PW, PH);
		TextCentered(TEXT("일시정지"), W * 0.5f, PY + 30.f * S, FLinearColor(1.f, 0.85f, 0.5f), 2.f * S);
		float Y = PY + 110.f * S;
		Button(EButton::Resume, TEXT("계속하기"), BX, Y, BW, BH);   Y += BH + Gap;
		Button(EButton::Settings, TEXT("설정"), BX, Y, BW, BH);     Y += BH + Gap;
		Button(EButton::Restart, TEXT("다시하기"), BX, Y, BW, BH);  Y += BH + Gap;
		Button(EButton::Quit, TEXT("게임 종료"), BX, Y, BW, BH);
	}
	else
	{
		const float RowH = 64.f * S;
		const float PH = 3 * RowH + BH + 200.f * S;
		const float PY = (H - PH) * 0.5f;
		DrawRect(FLinearColor(0.05f, 0.05f, 0.06f, 0.92f), PX, PY, PW, PH);
		TextCentered(TEXT("설정"), W * 0.5f, PY + 30.f * S, FLinearColor(1.f, 0.85f, 0.5f), 2.f * S);

		const float LX = PX + 40.f * S;
		const float SB = 52.f * S;
		const float RX = PX + PW - 40.f * S - SB;
		float Y = PY + 110.f * S;

		TextShadow(FString::Printf(TEXT("마우스 감도  %.1f"), FGSettings::Sensitivity), LX, Y + 12.f * S, FLinearColor::White, 1.2f * S);
		Button(EButton::SensDown, TEXT("-"), RX - SB - 10.f * S, Y, SB, SB);
		Button(EButton::SensUp, TEXT("+"), RX, Y, SB, SB);
		Y += RowH;

		TextShadow(FString::Printf(TEXT("음량  %d%%"), FMath::RoundToInt(FGSettings::Volume * 100.f)), LX, Y + 12.f * S, FLinearColor::White, 1.2f * S);
		Button(EButton::VolDown, TEXT("-"), RX - SB - 10.f * S, Y, SB, SB);
		Button(EButton::VolUp, TEXT("+"), RX, Y, SB, SB);
		Y += RowH;

		bool bWindowed = true;
		if (UGameUserSettings* GS = GEngine ? GEngine->GetGameUserSettings() : nullptr)
		{
			bWindowed = GS->GetFullscreenMode() == EWindowMode::Windowed;
		}
		TextShadow(TEXT("화면 모드"), LX, Y + 12.f * S, FLinearColor::White, 1.2f * S);
		Button(EButton::ToggleWindow, bWindowed ? TEXT("창 모드") : TEXT("전체 화면"), RX - 170.f * S + SB, Y, 170.f * S, SB);
		Y += RowH + 30.f * S;

		Button(EButton::Back, TEXT("뒤로"), BX, Y, BW, BH);
	}
}

// ---------------------------------------------------------------------------
// HUD
// ---------------------------------------------------------------------------

void AFGHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas)
	{
		return;
	}
	AFGCharacter* P = Cast<AFGCharacter>(GetOwningPawn());
	AFGGameMode* GM = GetWorld()->GetAuthGameMode<AFGGameMode>();
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	UiScale = H / 1080.f;
	const float S = UiScale;

	if (P)
	{
		// Screen flashes
		if (P->HurtFlash > 0.f)
		{
			DrawRect(FLinearColor(1.f, 0.f, 0.f, P->HurtFlash * 0.6f), 0, 0, W, H);
		}
		if (P->BlankFlash > 0.f)
		{
			DrawRect(FLinearColor(0.6f, 0.9f, 1.f, P->BlankFlash * 0.8f), 0, 0, W, H);
		}
		if (P->IsDodging())
		{
			DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.06f), 0, 0, W, H);
		}

		// --- Top-left status rows ---
		const float Box = 40.f * S;
		const float Gap = 4.f * S;
		const float X0 = 26.f * S;
		float Y = 24.f * S;

		// Health: hearts; lost health shows as gray hearts. Armor stacks to the right of them.
		float RowX = X0;
		for (int32 i = 0; i < P->MaxHealth; ++i)
		{
			Icon(i < P->Health ? HeartFull : HeartEmpty, RowX, Y, Box);
			RowX += Box + Gap;
		}
		RowX += Gap * 2.f;
		for (int32 i = 0; i < P->Armor; ++i)
		{
			Icon(ShieldIcon, RowX, Y, Box);
			RowX += Box * 0.85f + Gap;
		}
		Y += Box + Gap;

		// Blanks: just the round-topped shell icon
		for (int32 i = 0; i < P->Blanks; ++i)
		{
			Icon(BlankIcon, X0 + i * (Box * 0.75f + Gap), Y, Box);
		}
		Y += Box + Gap;

		// Keys: icon and count
		Icon(KeyIcon, X0, Y, Box);
		TextShadow(FString::Printf(TEXT("x %d"), P->Keys), X0 + Box + Gap * 2.f, Y + Box * 0.15f, FLinearColor::White, 1.2f * S);
		Y += Box + Gap * 4.f;

		// Passive items
		for (EFGPassive Item : P->Passives)
		{
			TextShadow(FG::PassiveName(Item), X0, Y, FG::PassiveColor(Item) * 0.5f + FLinearColor(0.5f, 0.5f, 0.5f, 0.5f), 0.8f * S);
			Y += 22.f * S;
		}

		if (!bMenuOpen)
		{
			// Crosshair
			const float CX = W * 0.5f;
			const float CY = H * 0.5f;
			const FLinearColor Cross(1.f, 1.f, 1.f, 0.85f);
			DrawRect(Cross, CX - 12.f * S, CY - 1.f * S, 8.f * S, 2.f * S);
			DrawRect(Cross, CX + 4.f * S, CY - 1.f * S, 8.f * S, 2.f * S);
			DrawRect(Cross, CX - 1.f * S, CY - 12.f * S, 2.f * S, 8.f * S);
			DrawRect(Cross, CX - 1.f * S, CY + 4.f * S, 2.f * S, 8.f * S);
		}

		// Ammo (bottom right)
		const FString Spare = P->Reserve < 0 ? FString(TEXT("INF")) : FString::FromInt(P->Reserve);
		const FString AmmoText = P->bReloading ? TEXT("RELOADING...")
			: (P->Ammo == 0 && P->Reserve == 0 ? TEXT("NO AMMO") : FString::Printf(TEXT("%d / %d   %s"), P->Ammo, P->MagSize, *Spare));
		float TW = 0.f, TH = 0.f;
		GetTextSize(AmmoText, TW, TH, GEngine->GetLargeFont(), 1.6f * S);
		TextShadow(AmmoText, W - TW - 40.f * S, H - TH - 40.f * S, P->Ammo == 0 || P->bReloading ? FLinearColor(1.f, 0.5f, 0.3f) : FLinearColor::White, 1.6f * S);
		const bool bManyRounds = P->MagSize > 12;
		const float PipStep = (bManyRounds ? 7.f : 12.f) * S;
		const float PipW = (bManyRounds ? 4.f : 8.f) * S;
		for (int32 i = 0; i < P->MagSize && i < 40; ++i)
		{
			const FLinearColor C = i < P->Ammo ? FLinearColor(1.f, 0.85f, 0.2f) : FLinearColor(0.3f, 0.3f, 0.3f, 0.7f);
			DrawRect(C, W - 40.f * S - (i + 1) * PipStep, H - TH - 62.f * S, PipW, 16.f * S);
		}
		DrawWeaponList(P);

		if (!bMenuOpen)
		{
			if (!P->FocusPrompt.IsEmpty())
			{
				TextCentered(P->FocusPrompt, W * 0.5f, H * 0.62f, FLinearColor(1.f, 0.95f, 0.7f), 1.2f * S);
			}
			if (P->ToastTimer > 0.f && !P->Toast.IsEmpty())
			{
				const float A = FMath::Clamp(P->ToastTimer * 2.f, 0.f, 1.f);
				TextCentered(P->Toast, W * 0.5f, H * 0.22f, FLinearColor(1.f, 1.f, 1.f, A), 1.5f * S);
			}
		}
	}

	if (GM)
	{
		// Minimap and floor number (top right)
		const float MapBottom = bMenuOpen ? 24.f * S : DrawMinimap(GM, W - 24.f * S, 24.f * S);
		const FString FloorText = FString::Printf(TEXT("FLOOR %d / %d"), GM->Floor, AFGGameMode::LastFloor);
		float TW = 0.f, TH = 0.f;
		GetTextSize(FloorText, TW, TH, GEngine->GetLargeFont(), 1.2f * S);
		TextShadow(FloorText, W - TW - 28.f * S, MapBottom + 8.f * S, FLinearColor::White, 1.2f * S);

		// Boss bar
		if (AFGBoss* Boss = GM->CurrentBoss.Get())
		{
			if (!Boss->bDead)
			{
				const float BW = 700.f * S;
				const float BH = 22.f * S;
				const float BX = (W - BW) * 0.5f;
				const float BY = 70.f * S;
				TextCentered(Boss->BossName(), W * 0.5f, BY - 34.f * S, FLinearColor(1.f, 0.8f, 0.6f), 1.2f * S);
				DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.7f), BX - 3.f * S, BY - 3.f * S, BW + 6.f * S, BH + 6.f * S);
				DrawRect(FLinearColor(0.75f, 0.05f, 0.05f), BX, BY, BW * FMath::Clamp(Boss->HP / Boss->MaxHP, 0.f, 1.f), BH);
			}
		}

		if ((GM->bGameOver || GM->bVictory) && !bMenuOpen)
		{
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.65f), 0, 0, W, H);
			const int32 Mins = FMath::FloorToInt(GM->RunTime / 60.f);
			const int32 Secs = FMath::FloorToInt(GM->RunTime) % 60;
			if (GM->bVictory)
			{
				TextCentered(TEXT("VICTORY!"), W * 0.5f, H * 0.36f, FLinearColor(1.f, 0.85f, 0.3f), 4.f * S);
				TextCentered(TEXT("You cleared all three floors."), W * 0.5f, H * 0.5f, FLinearColor::White, 1.5f * S);
			}
			else
			{
				TextCentered(TEXT("YOU DIED"), W * 0.5f, H * 0.36f, FLinearColor(0.9f, 0.1f, 0.1f), 4.f * S);
				TextCentered(FString::Printf(TEXT("Reached floor %d"), GM->Floor), W * 0.5f, H * 0.5f, FLinearColor::White, 1.5f * S);
			}
			TextCentered(FString::Printf(TEXT("Time %d:%02d"), Mins, Secs), W * 0.5f, H * 0.56f, FLinearColor::White, 1.2f * S);
			TextCentered(TEXT("Press ENTER to play again"), W * 0.5f, H * 0.66f, FLinearColor(0.8f, 0.9f, 1.f), 1.3f * S);
		}
	}

	if (bMenuOpen)
	{
		DrawMenu();
	}

	if (bConsoleClosePending)
	{
		bConsoleClosePending = false;
		CloseConsole();
	}

	// Console log fades out a few seconds after the console closes.
	const double Now = FPlatformTime::Seconds();
	const float Dt = LastDrawTime > 0.0 ? float(Now - LastDrawTime) : 0.f;
	LastDrawTime = Now;
	if (!bConsoleOpen)
	{
		ConsoleLogTimer = FMath::Max(0.f, ConsoleLogTimer - Dt);
	}
	if (bConsoleOpen || ConsoleLogTimer > 0.f)
	{
		DrawConsoleLog();
	}
}

void AFGHUD::DrawWeaponList(AFGCharacter* P)
{
	const float S = UiScale;
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	float Y = H - 150.f * S;
	for (int32 i = P->Weapons.Num() - 1; i >= 0; --i)
	{
		const bool bCur = i == P->WeaponIndex;
		const FString Name = FG::WeaponName(P->Weapons[i]);
		float TW = 0.f, TH = 0.f;
		const float Scale = (bCur ? 1.15f : 0.9f) * S;
		GetTextSize(Name, TW, TH, GEngine->GetLargeFont(), Scale);
		TextShadow(Name, W - TW - 40.f * S, Y - TH, bCur ? FLinearColor(1.f, 0.85f, 0.3f) : FLinearColor(0.75f, 0.75f, 0.75f, 0.7f), Scale);
		Y -= TH + 4.f * S;
	}
}

// ---------------------------------------------------------------------------
// Debug console
// ---------------------------------------------------------------------------

void AFGHUD::ToggleConsole()
{
	if (bConsoleOpen)
	{
		CloseConsole();
	}
	else
	{
		OpenConsole();
	}
}

void AFGHUD::OpenConsole()
{
	if (bConsoleOpen || !GEngine || !GEngine->GameViewport)
	{
		return;
	}
	bConsoleOpen = true;
	ConsoleOpenTime = FPlatformTime::Seconds();
	TWeakObjectPtr<AFGHUD> Self(this);

	ConsoleBox = SNew(SEditableTextBox)
		.HintText(FText::FromString(TEXT("command  (inv, give, give <item>, pool, floor1~3, floor2 boss)   ` or Esc to close")))
		.ClearKeyboardFocusOnCommit(false)
		.RevertTextOnEscape(true)
		.OnTextChanged_Lambda([Self](const FText& Text)
		{
			// Typing ` again closes the console.
			if (Self.IsValid() && Text.ToString().Contains(TEXT("`")))
			{
				if (FPlatformTime::Seconds() - Self->ConsoleOpenTime < 0.3)
				{
					// The key press that opened the console also typed a `; drop it.
					if (Self->ConsoleBox.IsValid())
					{
						Self->ConsoleBox->SetText(FText::FromString(Text.ToString().Replace(TEXT("`"), TEXT(""))));
					}
					return;
				}
				Self->bConsoleClosePending = true; // closed from DrawHUD, outside the widget callback
			}
		})
		.OnTextCommitted_Lambda([Self](const FText& Text, ETextCommit::Type Type)
		{
			if (!Self.IsValid())
			{
				return;
			}
			if (Type == ETextCommit::OnEnter)
			{
				const FString Cmd = Text.ToString().TrimStartAndEnd();
				if (Self->ConsoleBox.IsValid())
				{
					Self->ConsoleBox->SetText(FText::GetEmpty());
				}
				if (!Cmd.IsEmpty())
				{
					Self->ExecuteCommand(Cmd);
				}
				if (Self->bConsoleOpen && Self->ConsoleBox.IsValid())
				{
					FSlateApplication::Get().SetKeyboardFocus(Self->ConsoleBox, EFocusCause::SetDirectly);
				}
			}
			else if (Type == ETextCommit::OnCleared)
			{
				Self->bConsoleClosePending = true; // closed from DrawHUD, outside the widget callback
			}
		});

	ConsoleRoot = SNew(SBox)
		.VAlign(VAlign_Bottom)
		.HAlign(HAlign_Fill)
		.Padding(FMargin(20.f, 0.f, 20.f, 20.f))
		[
			ConsoleBox.ToSharedRef()
		];
	GEngine->GameViewport->AddViewportWidgetContent(ConsoleRoot.ToSharedRef(), 1000);

	UGameplayStatics::SetGamePaused(this, true);
	if (PlayerOwner)
	{
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(ConsoleBox);
		PlayerOwner->SetInputMode(Mode);
		PlayerOwner->bShowMouseCursor = true;
	}
	FSlateApplication::Get().SetKeyboardFocus(ConsoleBox, EFocusCause::SetDirectly);
	if (ConsoleLog.Num() == 0)
	{
		ConsolePrint(TEXT("Debug console. Commands: inv, give, give <item>, pool, floor1, floor2, floor3, floor1 boss ..."));
	}
}

void AFGHUD::CloseConsole()
{
	if (!bConsoleOpen)
	{
		return;
	}
	bConsoleOpen = false;
	if (GEngine && GEngine->GameViewport && ConsoleRoot.IsValid())
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(ConsoleRoot.ToSharedRef());
	}
	ConsoleRoot.Reset();
	ConsoleBox.Reset();
	ConsoleLogTimer = 4.f;
	if (bMenuOpen)
	{
		// Back to the pause menu.
		if (PlayerOwner)
		{
			FInputModeGameAndUI Mode;
			Mode.SetHideCursorDuringCapture(false);
			PlayerOwner->SetInputMode(Mode);
		}
		return;
	}
	UGameplayStatics::SetGamePaused(this, false);
	if (PlayerOwner)
	{
		PlayerOwner->SetInputMode(FInputModeGameOnly());
		PlayerOwner->bShowMouseCursor = false;
	}
}

void AFGHUD::ConsolePrint(const FString& Line)
{
	ConsoleLog.Add(Line);
	while (ConsoleLog.Num() > 22)
	{
		ConsoleLog.RemoveAt(0);
	}
	ConsoleLogTimer = 6.f;
}

void AFGHUD::DrawConsoleLog()
{
	const float S = UiScale;
	const float LineH = 22.f * S;
	const float Bottom = Canvas->ClipY - 70.f * S;
	const float Height = ConsoleLog.Num() * LineH + 12.f * S;
	const float Alpha = bConsoleOpen ? 1.f : FMath::Clamp(ConsoleLogTimer, 0.f, 1.f);
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f * Alpha), 20.f, Bottom - Height, Canvas->ClipX * 0.6f, Height);
	float Y = Bottom - Height + 6.f * S;
	for (const FString& Line : ConsoleLog)
	{
		DrawText(Line, FLinearColor(0.85f, 1.f, 0.85f, Alpha), 30.f, Y, GEngine->GetMediumFont(), 1.f * S);
		Y += LineH;
	}
}

namespace
{
	FString Norm(const FString& S)
	{
		return S.Replace(TEXT(" "), TEXT("")).Replace(TEXT("-"), TEXT("")).ToLower();
	}
}

void AFGHUD::ExecuteCommand(const FString& Command)
{
	ConsolePrint(FString::Printf(TEXT("> %s"), *Command));
	AFGCharacter* P = Cast<AFGCharacter>(GetOwningPawn());
	AFGGameMode* GM = GetWorld()->GetAuthGameMode<AFGGameMode>();
	TArray<FString> Args;
	Command.ToLower().ParseIntoArrayWS(Args);
	if (Args.Num() == 0)
	{
		return;
	}
	const FString Verb = Args[0];

	if (Verb == TEXT("pool"))
	{
		if (const UFGProjectilePool* Pool = UFGProjectilePool::Get(this))
		{
			ConsolePrint(Pool->DescribeStats());
		}
		return;
	}
		if (Verb == TEXT("inv"))
	{
		if (P)
		{
			P->bGodMode = !P->bGodMode;
			ConsolePrint(FString::Printf(TEXT("Invincible: %s"), P->bGodMode ? TEXT("ON") : TEXT("OFF")));
		}
		return;
	}

	if (Verb == TEXT("give"))
	{
		if (Args.Num() == 1)
		{
			ConsolePrint(TEXT("Weapons: pistol, smg, shotgun, bazooka, sniper"));
			ConsolePrint(TEXT("Consumables: heart, armor, blank, key, ammo"));
			FString Passives;
			for (int32 i = 0; i < static_cast<int32>(EFGPassive::Count); ++i)
			{
				const EFGPassive Item = static_cast<EFGPassive>(i);
				Passives += Norm(FG::PassiveName(Item));
				Passives += (i + 1 < static_cast<int32>(EFGPassive::Count)) ? TEXT(", ") : TEXT("");
			}
			ConsolePrint(FString::Printf(TEXT("Passives: %s"), *Passives));
			return;
		}
		if (!P)
		{
			return;
		}
		FString Name;
		for (int32 i = 1; i < Args.Num(); ++i) Name += Args[i];
		Name = Norm(Name);

		// Weapons
		for (int32 i = 0; i < static_cast<int32>(EFGWeapon::Count); ++i)
		{
			const EFGWeapon W = static_cast<EFGWeapon>(i);
			if (Name == Norm(FG::WeaponName(W)) || (W == EFGWeapon::Sniper && Name == TEXT("sniper")))
			{
				P->GiveWeapon(W);
				ConsolePrint(FString::Printf(TEXT("Gave %s"), *FG::WeaponName(W)));
				return;
			}
		}
		// Consumables (always given, even at full health)
		if (Name == TEXT("heart")) { P->Health = FMath::Min(P->MaxHealth, P->Health + 2); ConsolePrint(TEXT("Gave Heart")); return; }
		if (Name == TEXT("armor")) { P->Armor++; ConsolePrint(TEXT("Gave Armor")); return; }
		if (Name == TEXT("blank")) { P->Blanks++; ConsolePrint(TEXT("Gave Blank")); return; }
		if (Name == TEXT("key"))   { P->Keys++; ConsolePrint(TEXT("Gave Key")); return; }
		if (Name == TEXT("ammo") || Name == TEXT("ammobox")) { P->RefillAmmo(1.f, 0.5f); ConsolePrint(TEXT("Gave Ammo Box")); return; }
		// Passives
		for (int32 i = 0; i < static_cast<int32>(EFGPassive::Count); ++i)
		{
			const EFGPassive Item = static_cast<EFGPassive>(i);
			if (Name == Norm(FG::PassiveName(Item)))
			{
				P->ApplyPassive(Item);
				if (GM) GM->RemoveFromPassivePool(Item);
				ConsolePrint(FString::Printf(TEXT("Gave %s"), *FG::PassiveName(Item)));
				return;
			}
		}
		ConsolePrint(FString::Printf(TEXT("Unknown item '%s'. Type 'give' for the list."), *Name));
		return;
	}

	if (Verb.StartsWith(TEXT("floor")) && GM)
	{
		const int32 N = FCString::Atoi(*Verb.RightChop(5));
		if (N < 1 || N > AFGGameMode::LastFloor)
		{
			ConsolePrint(TEXT("Use floor1, floor2 or floor3 (add 'boss' to go to the boss room)."));
			return;
		}
		const bool bBoss = Args.Num() > 1 && Args[1] == TEXT("boss");
		GM->DebugGoToFloor(N, bBoss);
		ConsolePrint(FString::Printf(TEXT("Moved to floor %d%s"), N, bBoss ? TEXT(" boss room") : TEXT(" start")));
		return;
	}

	ConsolePrint(TEXT("Unknown command. Try: inv, give, give <item>, pool, floor1~3, floor2 boss"));
}

// ---------------------------------------------------------------------------
// Minimap
// ---------------------------------------------------------------------------

float AFGHUD::DrawMinimap(AFGGameMode* GM, float Right, float Top)
{
	AFGDungeon* Dungeon = GM ? GM->GetDungeon() : nullptr;
	if (!Dungeon || Dungeon->Rooms.Num() == 0)
	{
		return Top;
	}
	// Hidden while fighting.
	for (AFGRoom* R : Dungeon->Rooms)
	{
		if (R && R->IsFighting() && R->IsPlayerInside(-200.f))
		{
			return Top;
		}
	}

	const float S = UiScale;
	const float Size = 250.f * S;
	const float Pad = 12.f * S;
	const float L = Right - Size;

	// Map space: world +X is up on screen, world +Y is right.
	auto ToMap = [](const FVector& W) { return FVector2D(W.Y, -W.X); };
	FBox2D Bounds(ForceInit);
	for (AFGRoom* R : Dungeon->Rooms)
	{
		if (!R) continue;
		const FVector2D C = ToMap(R->GetActorLocation());
		Bounds += C - FVector2D(R->Half.Y, R->Half.X);
		Bounds += C + FVector2D(R->Half.Y, R->Half.X);
	}
	const FVector2D Ext = Bounds.GetSize();
	const float Scale = (Size - Pad * 2.f) / FMath::Max(1.f, FMath::Max(Ext.X, Ext.Y));
	const FVector2D Offset = FVector2D(L, Top) + FVector2D(Pad, Pad) + (FVector2D(Size - Pad * 2.f) - Ext * Scale) * 0.5f;
	auto Screen = [&](const FVector2D& M) { return Offset + (M - Bounds.Min) * Scale; };

	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.35f), L, Top, Size, Size);

	// Corridors between linked rooms, once one side has been visited.
	const float CorW = FMath::Max(3.f * S, FGLayout::DoorW * Scale);
	for (AFGRoom* R : Dungeon->Rooms)
	{
		if (!R) continue;
		for (const TWeakObjectPtr<AFGRoom>& LinkPtr : R->Links)
		{
			AFGRoom* O = LinkPtr.Get();
			if (!O || O < R || !(R->bVisited || O->bVisited)) continue;
			// Run from wall to wall so the corridor never overlaps the (see-through) rooms.
			const FVector Delta = O->GetActorLocation() - R->GetActorLocation();
			const bool bAlongX = FMath::Abs(Delta.X) > FMath::Abs(Delta.Y);
			const FVector Dir = bAlongX ? FVector(FMath::Sign(Delta.X), 0, 0) : FVector(0, FMath::Sign(Delta.Y), 0);
			const float HalfR = bAlongX ? R->Half.X : R->Half.Y;
			const float HalfO = bAlongX ? O->Half.X : O->Half.Y;
			const float EdgePad = 2.f / Scale; // clear the room outline
			const FVector2D A = Screen(ToMap(R->GetActorLocation() + Dir * (HalfR + EdgePad)));
			const FVector2D B = Screen(ToMap(O->GetActorLocation() - Dir * (HalfO + EdgePad)));
			const float Alpha = (R->bVisited && O->bVisited) ? 0.85f : 0.4f;
			const FVector2D Min(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y));
			const FVector2D Max(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y));
			if (FMath::Abs(A.X - B.X) > FMath::Abs(A.Y - B.Y))
				DrawRect(FLinearColor(0.75f, 0.75f, 0.78f, Alpha), Min.X, Min.Y - CorW * 0.5f, Max.X - Min.X, CorW);
			else
				DrawRect(FLinearColor(0.75f, 0.75f, 0.78f, Alpha), Min.X - CorW * 0.5f, Min.Y, CorW, Max.Y - Min.Y);
		}
	}

	// Rooms: visited ones solid, revealed ones see-through.
	for (AFGRoom* R : Dungeon->Rooms)
	{
		if (!R || !R->bRevealed) continue;
		const FVector2D C = Screen(ToMap(R->GetActorLocation()));
		const FVector2D HalfPx = FVector2D(R->Half.Y, R->Half.X) * Scale;
		const float Alpha = R->bVisited ? 0.92f : 0.4f;
		const bool bHere = R->IsPlayerInside(0.f);
		const FLinearColor Edge(0.1f, 0.1f, 0.12f, Alpha);
		const FLinearColor Fill = bHere ? FLinearColor(1.f, 0.85f, 0.45f, Alpha) : FLinearColor(0.78f, 0.78f, 0.82f, Alpha);
		DrawRect(Edge, C.X - HalfPx.X - 2.f, C.Y - HalfPx.Y - 2.f, HalfPx.X * 2.f + 4.f, HalfPx.Y * 2.f + 4.f);
		DrawRect(Fill, C.X - HalfPx.X, C.Y - HalfPx.Y, HalfPx.X * 2.f, HalfPx.Y * 2.f);

		UTexture2D* Tex = R->Type == EFGRoomType::Chest ? ChestIcon.Get() : (R->Type == EFGRoomType::Boss ? SkullIcon.Get() : nullptr);
		if (Tex)
		{
			const float IconSize = FMath::Min(26.f * S, FMath::Min(HalfPx.X, HalfPx.Y) * 2.2f);
			DrawTexture(Tex, C.X - IconSize * 0.5f, C.Y - IconSize * 0.5f, IconSize, IconSize, 0.f, 0.f, 1.f, 1.f,
				FLinearColor(1.f, 1.f, 1.f, R->bVisited ? 1.f : 0.6f), BLEND_Translucent);
		}
	}

	// Player marker and facing.
	if (APawn* P = GetOwningPawn())
	{
		const FVector2D C = Screen(ToMap(P->GetActorLocation()));
		const FVector Fwd = P->GetControlRotation().Vector();
		const FVector2D Dir = ToMap(FVector(Fwd.X, Fwd.Y, 0.f)).GetSafeNormal();
		DrawLine(C.X, C.Y, C.X + Dir.X * 12.f * S, C.Y + Dir.Y * 12.f * S, FLinearColor(1.f, 0.2f, 0.1f), 3.f * S);
		DrawRect(FLinearColor(1.f, 0.2f, 0.1f), C.X - 4.f * S, C.Y - 4.f * S, 8.f * S, 8.f * S);
	}
	return Top + Size;
}
