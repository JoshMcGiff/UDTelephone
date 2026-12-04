/*
 * LangSaveSubsystem
 *
 * Owns the save file. Loads it when the game starts, and writes it whenever progress changes.
 *
 *   Loading:  Initialize() reads the file (or starts fresh). ULearnerSubsystem reads its data during its
 *             own Initialize; UQuestSubsystem reads quests when the level begins; each NPC reads its
 *             disposition in BeginPlay.
 *   Saving:   anything that changes progress calls MarkDirty(). The actual write happens once, on the
 *             next tick, so a burst of changes (quest completed + points + disposition) is one write.
 *             SaveNow() gathers the current state from the learner, the quest system and the NPCs.
 *
 * Game-instance subsystem: GetGameInstance()->GetSubsystem<ULangSaveSubsystem>().
 */
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "LangSaveSubsystem.generated.h"

class ULangSaveGame;
enum class ECharacterBody : uint8;
enum class ECharacterGender : uint8;
struct FCharacterAppearance;

UCLASS()
class LANGGAME_API ULangSaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The loaded (or fresh) save data. Never null after Initialize. */
	ULangSaveGame* GetData() const { return Data; }

	/** True once the player has picked a character. Cleared by ResetProgress, like everything else in the save. */
	bool HasChosenCharacter() const;
	ECharacterBody GetPlayerBody() const;
	void SetPlayerBody(ECharacterBody Body);
	/** The customised character from the picker: gender, body and every part. Marks the character as chosen. */
	void SetPlayerCharacter(ECharacterGender Gender, const FCharacterAppearance& Look);
	ECharacterGender GetPlayerGender() const;
	/** Body is FromGender if the save predates the customiser (then only GetPlayerBody is meaningful). */
	FCharacterAppearance GetPlayerAppearance() const;

	/** Schedule a save at the next tick. Cheap to call often. */
	void MarkDirty();

	/** Gather the current state and write it to disk immediately. */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void SaveNow();

	/**
	 * Delete the save file, reset all progress in memory, and reload the current level so quests and NPCs
	 * start fresh. The character and language pickers appear again because neither is chosen.
	 */
	UFUNCTION(BlueprintCallable, Category = "Save")
	void ResetProgress();

	/** Level name without the PIE prefix, used to tie saved quests to their level. */
	static FString GetLevelName(const UWorld* World);

private:
	/** The game world, if one is running (null during shutdown or before the first level). */
	UWorld* GetGameWorld() const;

	UPROPERTY()
	TObjectPtr<ULangSaveGame> Data;

	/** Handle of the pending end-of-frame save, if one is scheduled. */
	FTSTicker::FDelegateHandle PendingSave;

	static const TCHAR* SlotName;
	static constexpr int32 UserIndex = 0;
};
