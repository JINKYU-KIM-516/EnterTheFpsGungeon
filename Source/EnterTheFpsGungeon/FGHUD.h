#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "FGHUD.generated.h"

class UTexture2D;

/** Canvas-drawn HUD and pause menu. Icons are generated in code, so no texture assets are needed. */
UCLASS()
class AFGHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void DrawHUD() override;

	bool IsMenuOpen() const { return bMenuOpen; }
	void ToggleMenu();
	void CloseMenu();
	/** Mouse click while the menu is open. */
	void HandleMenuClick();
	void ShowSettingsPage() { if (bMenuOpen) Page = EPage::Settings; }

	// --- Debug console (` key) ---
	void ToggleConsole();
	bool IsConsoleOpen() const { return bConsoleOpen; }
	/** Runs one console command and prints the result in the console log. */
	void ExecuteCommand(const FString& Command);

private:
	enum class EButton : uint8 { Resume, Settings, Restart, Quit, SensDown, SensUp, VolDown, VolUp, ToggleWindow, Back };
	enum class EPage : uint8 { Main, Settings };

	struct FButton
	{
		EButton Id;
		FVector2D Pos;
		FVector2D Size;
	};

	void OpenMenu();
	void DrawMenu();
	bool Button(EButton Id, const FString& Label, float X, float Y, float W, float H);
	void OnButton(EButton Id);
	FVector2D MousePos() const;

	void Icon(UTexture2D* Tex, float X, float Y, float Size);
	void TextCentered(const FString& Text, float CX, float Y, const FLinearColor& Color, float Scale);
	void TextShadow(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale);

	UPROPERTY()
	TObjectPtr<UTexture2D> HeartFull;
	UPROPERTY()
	TObjectPtr<UTexture2D> HeartEmpty;
	UPROPERTY()
	TObjectPtr<UTexture2D> ShieldIcon;
	UPROPERTY()
	TObjectPtr<UTexture2D> BlankIcon;
	UPROPERTY()
	TObjectPtr<UTexture2D> KeyIcon;
	UPROPERTY()
	TObjectPtr<UTexture2D> ChestIcon;
	UPROPERTY()
	TObjectPtr<UTexture2D> SkullIcon;

	/** Top-right minimap. Returns the bottom edge so text can go below it. */
	float DrawMinimap(class AFGGameMode* GM, float Right, float Top);

	void OpenConsole();
	void CloseConsole();
	void ConsolePrint(const FString& Line);
	void DrawConsoleLog();
	void DrawWeaponList(class AFGCharacter* P);

	bool bConsoleOpen = false;
	bool bConsoleClosePending = false;
	double ConsoleOpenTime = 0.0;
	TSharedPtr<class SWidget> ConsoleRoot;
	TSharedPtr<class SEditableTextBox> ConsoleBox;
	TArray<FString> ConsoleLog;
	float ConsoleLogTimer = 0.f;
	double LastDrawTime = 0.0;

	bool bMenuOpen = false;
	EPage Page = EPage::Main;
	TArray<FButton> Buttons;
	float UiScale = 1.f;
};
