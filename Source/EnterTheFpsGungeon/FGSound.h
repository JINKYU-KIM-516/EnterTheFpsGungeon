#pragma once

#include "CoreMinimal.h"

/** Sounds are synthesized in code at runtime, so the game ships no audio files. */
enum class EFGSound : uint8
{
	Shot,
	EnemyShot,
	Explosion,
	Hurt,
	Dodge,
	EnemyHit,
	MenuClick,
	Count
};

namespace FGSound
{
	/** Plays a sound. If Location is given, volume falls off with distance from the player. */
	void Play(const UObject* WorldContext, EFGSound Sound, float Volume = 1.f, const FVector* Location = nullptr);

	/** How many sounds actually started playing (for the smoke test). */
	extern int32 NumStarted;
}

/** Player settings, saved in GameUserSettings.ini. */
namespace FGSettings
{
	extern float Sensitivity; // 0.2 .. 3.0
	extern float Volume;      // 0.0 .. 1.0
	void Load();
	void Save();
}
