#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GameSoundSubsystem.generated.h"

class USoundBase;
class UAudioComponent;

/** The game's sound effects. Each one is an asset in /Game/Audio named SFX_<name> (see GameSoundSubsystem.cpp). */
UENUM(BlueprintType)
enum class ELangSound : uint8
{
	SendMessage,    // the player sends a message to an NPC
	WordTap,        // a word in an NPC's line is tapped
	TalkStart,      // a conversation with an NPC opens
	QuestOffered,   // a new quest has come in
	QuestComplete,  // a quest is handed in and done
	MenuOpen,       // the menu, journal or word library opens
	MenuBack,       // ... and closes
};

/**
 * Plays the game's sound effects and the background music.
 *
 * Sounds are found by name in /Game/Audio (SFX_SendMessage, SFX_QuestComplete, ..., MUS_Background), loaded the first time
 * they're needed. A missing asset is logged once and then skipped, so the game runs fine without them.
 *
 * Usage:  UGameSoundSubsystem::Play(this, ELangSound::QuestComplete);
 */
UCLASS(Config = Game)
class LANGGAME_API UGameSoundSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** Plays a sound effect (2D, not positioned in the world). WorldContext: any actor, widget or world subsystem. */
	UFUNCTION(BlueprintCallable, Category = "Sound", meta = (WorldContext = "WorldContext"))
	static void Play(const UObject* WorldContext, ELangSound Sound);

	/** Starts the looping background music if it isn't playing already. Called by the HUD when a level starts. */
	UFUNCTION(BlueprintCallable, Category = "Sound", meta = (WorldContext = "WorldContext"))
	static void StartMusic(const UObject* WorldContext);

	UFUNCTION(BlueprintCallable, Category = "Sound")
	void SetMusicVolume(float Volume);

	/** Set in DefaultGame.ini under [/Script/langgame.GameSoundSubsystem]. */
	UPROPERTY(Config, BlueprintReadWrite, Category = "Sound")
	float MusicVolume = 0.35f;

	UPROPERTY(Config, BlueprintReadWrite, Category = "Sound")
	float EffectsVolume = 0.8f;

private:
	USoundBase* Find(const TArray<FString>& Names);
	USoundBase* FindOne(const FString& AssetName, bool bWarn);
	static UGameSoundSubsystem* Get(const UObject* WorldContext);

	UPROPERTY()
	TMap<FString, TObjectPtr<USoundBase>> Loaded;

	TSet<FString> Missing;

	UPROPERTY()
	TObjectPtr<UAudioComponent> Music;
};
