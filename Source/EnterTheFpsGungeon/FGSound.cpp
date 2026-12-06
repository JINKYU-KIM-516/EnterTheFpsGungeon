#include "FGSound.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Sound/SoundWaveProcedural.h"
#include "TimerManager.h"
#include "UObject/Package.h"

namespace FGSettings
{
	float Sensitivity = 1.f;
	float Volume = 0.8f;
	static const TCHAR* Section = TEXT("/Script/EnterTheFpsGungeon.FGSettings");

	void Load()
	{
		static bool bLoaded = false;
		if (bLoaded || !GConfig)
		{
			return;
		}
		bLoaded = true;
		GConfig->GetFloat(Section, TEXT("Sensitivity"), Sensitivity, GGameUserSettingsIni);
		GConfig->GetFloat(Section, TEXT("Volume"), Volume, GGameUserSettingsIni);
		Sensitivity = FMath::Clamp(Sensitivity, 0.2f, 3.f);
		Volume = FMath::Clamp(Volume, 0.f, 1.f);
	}

	void Save()
	{
		if (!GConfig)
		{
			return;
		}
		GConfig->SetFloat(Section, TEXT("Sensitivity"), Sensitivity, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("Volume"), Volume, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

namespace
{
	constexpr int32 SampleRate = 44100;

	struct FSynth
	{
		TArray<float> Buf;
		FRandomStream Rng;
		explicit FSynth(float Seconds, int32 Seed) : Rng(Seed) { Buf.SetNumZeroed(FMath::CeilToInt(Seconds * SampleRate)); }
		int32 Num() const { return Buf.Num(); }
		static float T(int32 i) { return float(i) / SampleRate; }
		float Noise() { return Rng.FRandRange(-1.f, 1.f); }
	};

	void Normalize(TArray<float>& B, float Peak)
	{
		float M = 0.f;
		for (float S : B) M = FMath::Max(M, FMath::Abs(S));
		if (M > 0.f)
		{
			for (float& S : B) S *= Peak / M;
		}
		// Short fade-out to avoid a click at the end.
		const int32 Fade = FMath::Min(B.Num(), 220);
		for (int32 i = 0; i < Fade; ++i)
		{
			B[B.Num() - 1 - i] *= float(i) / Fade;
		}
	}

	TArray<float> Make(EFGSound S)
	{
		switch (S)
		{
		case EFGSound::Shot:
		{
			FSynth X(0.25f, 11);
			float Lp = 0.f, Phase = 0.f;
			for (int32 i = 0; i < X.Num(); ++i)
			{
				const float t = FSynth::T(i);
				Lp += 0.35f * (X.Noise() - Lp);
				const float Freq = 150.f * FMath::Exp(-t * 9.f) + 55.f;
				Phase += 2.f * PI * Freq / SampleRate;
				const float Thump = FMath::Sin(Phase) * FMath::Exp(-t * 20.f);
				const float Crack = Lp * FMath::Exp(-t * 32.f);
				const float Click = i < 60 ? X.Noise() * (1.f - i / 60.f) : 0.f;
				X.Buf[i] = Crack * 0.9f + Thump * 0.8f + Click * 0.6f;
			}
			Normalize(X.Buf, 0.9f);
			return X.Buf;
		}
		case EFGSound::EnemyShot:
		{
			FSynth X(0.3f, 12);
			float Lp = 0.f, Phase = 0.f;
			for (int32 i = 0; i < X.Num(); ++i)
			{
				const float t = FSynth::T(i);
				Lp += 0.12f * (X.Noise() - Lp);
				const float Freq = 95.f * FMath::Exp(-t * 7.f) + 40.f;
				Phase += 2.f * PI * Freq / SampleRate;
				X.Buf[i] = Lp * FMath::Exp(-t * 22.f) * 1.2f + FMath::Sin(Phase) * FMath::Exp(-t * 14.f);
			}
			Normalize(X.Buf, 0.8f);
			return X.Buf;
		}
		case EFGSound::Explosion:
		{
			FSynth X(1.3f, 13);
			float Lp = 0.f, Lp2 = 0.f, Phase = 0.f;
			for (int32 i = 0; i < X.Num(); ++i)
			{
				const float t = FSynth::T(i);
				Lp += 0.08f * (X.Noise() - Lp);
				Lp2 += 0.02f * (Lp - Lp2);
				Phase += 2.f * PI * (38.f + 30.f * FMath::Exp(-t * 6.f)) / SampleRate;
				const float Env = FMath::Min(1.f, t / 0.006f) * FMath::Exp(-t * 3.2f);
				const float Crackle = (X.Rng.FRand() < 0.002f * FMath::Exp(-t * 2.f)) ? X.Noise() * 2.f : 0.f;
				X.Buf[i] = (Lp * 1.5f + Lp2 * 5.f + FMath::Sin(Phase) * 0.9f) * Env + Crackle * Env;
			}
			Normalize(X.Buf, 0.95f);
			return X.Buf;
		}
		case EFGSound::Hurt:
		{
			FSynth X(0.32f, 14);
			float Phase = 0.f, Lp = 0.f;
			for (int32 i = 0; i < X.Num(); ++i)
			{
				const float t = FSynth::T(i);
				const float Freq = 180.f + 380.f * FMath::Exp(-t * 10.f);
				Phase += Freq / SampleRate;
				const float Saw = 2.f * (Phase - FMath::FloorToFloat(Phase)) - 1.f;
				Lp += 0.25f * (Saw - Lp);
				const float Hit = i < 1300 ? X.Noise() * (1.f - i / 1300.f) : 0.f;
				X.Buf[i] = Lp * FMath::Exp(-t * 8.f) + Hit * 0.5f;
			}
			Normalize(X.Buf, 0.85f);
			return X.Buf;
		}
		case EFGSound::Dodge:
		{
			FSynth X(0.42f, 15);
			float Lo = 0.f, Lo2 = 0.f;
			const float Dur = X.Num() / float(SampleRate);
			for (int32 i = 0; i < X.Num(); ++i)
			{
				const float t = FSynth::T(i);
				const float A = t / Dur;
				// Band of noise whose centre sweeps up then down: a whoosh.
				const float Cut = 0.02f + 0.12f * FMath::Sin(A * PI);
				Lo += Cut * (X.Noise() - Lo);
				Lo2 += Cut * 0.5f * (Lo - Lo2);
				X.Buf[i] = (Lo - Lo2) * FMath::Pow(FMath::Sin(A * PI), 1.5f);
			}
			Normalize(X.Buf, 0.7f);
			return X.Buf;
		}
		case EFGSound::EnemyHit:
		{
			FSynth X(0.09f, 16);
			float Phase = 0.f, Prev = 0.f;
			for (int32 i = 0; i < X.Num(); ++i)
			{
				const float t = FSynth::T(i);
				Phase += 2.f * PI * 900.f / SampleRate;
				const float N = X.Noise();
				const float Hp = N - Prev;
				Prev = N;
				X.Buf[i] = (Hp * 0.5f + FMath::Sin(Phase) * 0.6f) * FMath::Exp(-t * 55.f);
			}
			Normalize(X.Buf, 0.6f);
			return X.Buf;
		}
		case EFGSound::MenuClick:
		default:
		{
			FSynth X(0.06f, 17);
			float Phase = 0.f;
			for (int32 i = 0; i < X.Num(); ++i)
			{
				const float t = FSynth::T(i);
				Phase += 2.f * PI * 1400.f / SampleRate;
				X.Buf[i] = FMath::Sin(Phase) * FMath::Exp(-t * 70.f);
			}
			Normalize(X.Buf, 0.5f);
			return X.Buf;
		}
		}
	}

	const TArray<uint8>& GetPcm(EFGSound S, float& OutSeconds)
	{
		static TArray<uint8> Cache[static_cast<int32>(EFGSound::Count)];
		static float Seconds[static_cast<int32>(EFGSound::Count)] = {};
		const int32 Index = static_cast<int32>(S);
		if (Cache[Index].Num() == 0)
		{
			const TArray<float> F = Make(S);
			Cache[Index].SetNumUninitialized(F.Num() * sizeof(int16));
			int16* Out = reinterpret_cast<int16*>(Cache[Index].GetData());
			for (int32 i = 0; i < F.Num(); ++i)
			{
				Out[i] = static_cast<int16>(FMath::Clamp(F[i], -1.f, 1.f) * 32767.f);
			}
			Seconds[Index] = F.Num() / float(SampleRate);
		}
		OutSeconds = Seconds[Index];
		return Cache[Index];
	}
}

int32 FGSound::NumStarted = 0;

void FGSound::Play(const UObject* WorldContext, EFGSound Sound, float Volume, const FVector* Location)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	FGSettings::Load();
	float V = Volume * FGSettings::Volume;
	if (Location)
	{
		if (APawn* P = UGameplayStatics::GetPlayerPawn(World, 0))
		{
			const float D = FVector::Dist(P->GetActorLocation(), *Location);
			V *= FMath::Clamp(1.f - D / 4500.f, 0.12f, 1.f);
		}
	}
	if (V <= 0.01f)
	{
		return;
	}

	float Seconds = 0.f;
	const TArray<uint8>& Pcm = GetPcm(Sound, Seconds);

	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(GetTransientPackage());
	Wave->SetSampleRate(SampleRate);
	Wave->NumChannels = 1;
	Wave->Duration = Seconds;
	Wave->SoundGroup = SOUNDGROUP_Default;
	Wave->bLooping = false;
	Wave->QueueAudio(Pcm.GetData(), Pcm.Num());

	const float Pitch = (Sound == EFGSound::Shot || Sound == EFGSound::EnemyShot || Sound == EFGSound::EnemyHit)
		? FMath::FRandRange(0.92f, 1.08f) : 1.f;
	UAudioComponent* Audio = UGameplayStatics::SpawnSound2D(World, Wave, V, Pitch);
	if (Audio)
	{
		++NumStarted;
		FTimerHandle Handle;
		TWeakObjectPtr<UAudioComponent> Weak(Audio);
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Weak]()
		{
			if (Weak.IsValid())
			{
				Weak->Stop();
			}
		}), Seconds / Pitch + 0.1f, false);
	}
}
