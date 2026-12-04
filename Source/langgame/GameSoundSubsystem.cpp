#include "GameSoundSubsystem.h"

#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"

namespace
{
	// Asset names to try, in order: the tidy name first, then the name the original file imports as.
	TArray<FString> AssetsFor(ELangSound Sound)
	{
		switch (Sound)
		{
		case ELangSound::SendMessage:   return { TEXT("SFX_SendMessage"), TEXT("button_press_1-sendentermsg") };
		case ELangSound::WordTap:       return { TEXT("SFX_WordTap"), TEXT("button_press_2") };
		case ELangSound::TalkStart:     return { TEXT("SFX_TalkStart"), TEXT("menu_3") };
		case ELangSound::QuestOffered:  return { TEXT("SFX_QuestOffered"), TEXT("shimmer-questhascomein") };
		case ELangSound::QuestComplete: return { TEXT("SFX_QuestComplete"), TEXT("high_fx-questcomplete") };
		case ELangSound::MenuOpen:      return { TEXT("SFX_MenuOpen"), TEXT("menu_1-advance") };
		case ELangSound::MenuBack:      return { TEXT("SFX_MenuBack"), TEXT("menu_2-back") };
		}
		return {};
	}

	TArray<FString> MusicAssets() { return { TEXT("MUS_Background"), TEXT("backgroundtrackplayalltime") }; }
}

UGameSoundSubsystem* UGameSoundSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UGameSoundSubsystem>() : nullptr;
}

USoundBase* UGameSoundSubsystem::Find(const TArray<FString>& Names)
{
	for (const FString& Name : Names)
	{
		if (USoundBase* Sound = FindOne(Name, Name == Names.Last()))
		{
			return Sound;
		}
	}
	return nullptr;
}

USoundBase* UGameSoundSubsystem::FindOne(const FString& AssetName, bool bWarn)
{
	if (TObjectPtr<USoundBase>* Hit = Loaded.Find(AssetName))
	{
		return *Hit;
	}
	if (Missing.Contains(AssetName))
	{
		return nullptr;
	}
	const FString Path = FString::Printf(TEXT("/Game/Audio/%s.%s"), *AssetName, *AssetName);
	USoundBase* Sound = LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn);
	if (!Sound)
	{
		if (bWarn)
		{
			UE_LOG(LogTemp, Warning, TEXT("[Sound] %s not found in Content/Audio."), *AssetName);
		}
		Missing.Add(AssetName);
		return nullptr;
	}
	Loaded.Add(AssetName, Sound);
	return Sound;
}

void UGameSoundSubsystem::Play(const UObject* WorldContext, ELangSound Sound)
{
	UGameSoundSubsystem* Self = Get(WorldContext);
	if (!Self)
	{
		return;
	}
	if (USoundBase* S = Self->Find(AssetsFor(Sound)))
	{
		UGameplayStatics::PlaySound2D(WorldContext, S, Self->EffectsVolume);
	}
}

void UGameSoundSubsystem::StartMusic(const UObject* WorldContext)
{
	UGameSoundSubsystem* Self = Get(WorldContext);
	if (!Self || (Self->Music && Self->Music->IsPlaying()))
	{
		return;
	}
	USoundBase* S = Self->Find(MusicAssets());
	if (!S)
	{
		return;
	}
	if (USoundWave* Wave = Cast<USoundWave>(S))
	{
		Wave->bLooping = true; // plays for the whole session
	}
	// Kept across level loads and not destroyed when it ends, so returning to the level doesn't restart the track.
	Self->Music = UGameplayStatics::SpawnSound2D(WorldContext, S, Self->MusicVolume, 1.f, 0.f, nullptr, true, false);
}

void UGameSoundSubsystem::SetMusicVolume(float Volume)
{
	MusicVolume = FMath::Clamp(Volume, 0.f, 1.f);
	if (Music)
	{
		Music->SetVolumeMultiplier(MusicVolume);
	}
}
