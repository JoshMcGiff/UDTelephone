/*
 * LangSaveGame
 *
 * The data written to disk between play sessions (Saved/SaveGames/LangGameProgress.sav).
 * It's a plain container: ULangSaveSubsystem fills it from the live game and reads it back on start.
 *
 * Every UPROPERTY here is saved automatically by Unreal's SaveGameToSlot. Object pointers can't be
 * stored meaningfully, so NPCs are referred to by ID (ACharacter_NPC::GetNPCId) instead.
 *
 * If you change the layout in a way old saves can't handle, bump CurrentVersion; older saves are then
 * discarded on load rather than half-applied.
 */
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "LanguageTypes.h"
#include "NPCQuestTypes.h"
#include "LearnerSubsystem.h"
#include "CharacterAnimComponent.h"
#include "CharacterAppearanceComponent.h"
#include "LangApiTypes.h"
#include "LangSaveGame.generated.h"

/** One NPC's saved conversation memory. */
USTRUCT()
struct FNPCSavedMemory {
	GENERATED_BODY()

	/** Recent lines (up to the NPC's MaxHistoryTurns). */
	UPROPERTY()
	TArray<FDialogueTurn> History;

	/** Long-term summary written by the API. */
	UPROPERTY()
	FString Summary;

	/** Lines not yet folded into the summary. */
	UPROPERTY()
	int32 UnsummarizedLines = 0;
};

UCLASS()
class LANGGAME_API ULangSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentVersion = 1;

	UPROPERTY()
	int32 Version = CurrentVersion;

	// ── Player character ────────────────────────────────────────────────────

	/** False on a fresh save (and on saves from before the picker existed): the character picker is shown. */
	UPROPERTY()
	bool bCharacterChosen = false;

	UPROPERTY()
	ECharacterBody PlayerBody = ECharacterBody::Woman;

	UPROPERTY()
	ECharacterGender PlayerGender = ECharacterGender::Woman;

	/** Every part chosen on the picker (Body is Man or Woman). Body FromGender = a save from before the customiser. */
	UPROPERTY()
	FCharacterAppearance PlayerAppearance;

	// ── Learner (ULearnerSubsystem) ─────────────────────────────────────────

	UPROPERTY()
	bool bLanguageChosen = false;

	UPROPERTY()
	ELearningLanguage LearningLanguage = ELearningLanguage::English;

	/** Points are kept separately for each language. */
	UPROPERTY()
	TMap<ELearningLanguage, int32> PointsByLanguage;

	/** Coins are one wallet for the whole game, whatever the language. */
	UPROPERTY()
	int32 Coins = 0;

	UPROPERTY()
	TArray<FWordBankEntry> Words;

	/** Word-bank keys ("es:teighnuh") the API said aren't words, so they're never added again. */
	UPROPERTY()
	TArray<FString> RejectedWords;

	/** Word info from the API, keyed like the word bank ("es:manzana"), so words aren't looked up again. */
	UPROPERTY()
	TMap<FString, FWordInfo> WordInfoCache;

	/** Word as met -> its lemma / part of speech / verb form ("ga:chuaigh" -> téigh, verb, past), from the API's word_forms. */
	UPROPERTY()
	TMap<FString, FWordForm> WordForms;

	// ── Quests (UQuestSubsystem) ────────────────────────────────────────────

	/** The level these quests belong to. Quests are only restored into the same level. */
	UPROPERTY()
	FString QuestsMapName;

	/** Every quest, including completed ones. Giver/Target pointers are always null here; IDs are used instead. */
	UPROPERTY()
	TArray<FNPCQuest> Quests;

	UPROPERTY()
	int32 NextQuestId = 1;

	// ── NPCs ────────────────────────────────────────────────────────────────

	/** Each NPC's DispositionScore, keyed by NPC ID, so NPCs remember how they feel about the player. */
	UPROPERTY()
	TMap<FString, float> NpcDispositions;

	/** Each NPC's conversation history and memory summary, keyed by NPC ID. */
	UPROPERTY()
	TMap<FString, FNPCSavedMemory> NpcMemories;
};
