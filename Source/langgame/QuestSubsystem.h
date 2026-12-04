#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "NPCQuestTypes.h"
#include "LanguageTypes.h"
#include "Engine/TimerHandle.h"
#include "LanguageTypes.h"
#include "QuestSubsystem.generated.h"

class ACharacter_NPC;

/** What the marker over an NPC's head shows (UNPCNameplateWidget). */
enum class ENPCQuestMarker : uint8
{
	None,
	/** "!" - can hand out a new quest in the learning language. */
	QuestAvailable,
	/** "..." - an active quest sends the player here to ask about something. */
	AskMe,
	/** "?" - the player has the answer to this NPC's quest and should report back. */
	ReadyToReport,
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNPCQuestEvent, const FNPCQuest&, Quest);

/**
 * Tracks every "go ask X about Y" quest in the current world. This is the source of truth for
 * quest state: the API generates quests and judges the player, but only this class changes state.
 *
 * Quest lifecycle (ENPCQuestState):
 *
 *   RequestQuest()            MarkInformationGathered()          CompleteQuest()
 *   ─────────────> Assigned ─────────────────────────> InformationGathered ──────────────> Completed
 *                  (player sent         (target NPC told the player          (player reported back
 *                   to the target)       the answer)                          correctly to the giver)
 *
 * Rules enforced here:
 *   - A giver has at most one active (not completed) quest at a time.
 *   - Giver and target must both speak the player's learning language.
 *   - A giver won't send the player to ask the same NPC the same topic twice (completed quests are
 *     passed to the generator so it can avoid repeats).
 *
 * Completed quests stay in the list so the "don't repeat" rule works and the journal can show them.
 *
 * Languages: each quest remembers the learning language it was created in. Only quests in the current
 * learning language are "in play" (they progress, appear on screen, and block a giver from offering
 * another). Quests from other languages are paused, not deleted, and resume if the player switches back.
 *
 * Saving: quests are saved by ULangSaveSubsystem (WriteToSave) and restored when the level starts
 * (OnWorldBeginPlay). Restored quests only know their NPCs by ID at first; each NPC calls RegisterNPC
 * from its BeginPlay to fill in the actor pointers. That's also why all lookups here compare IDs.
 */
UCLASS()
class LANGGAME_API UQuestSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	using FQuestRequestCallback = TFunction<void(bool bAssigned, const FNPCQuest& Quest)>;

	/** Restores saved quests for this level. Runs before any actor's BeginPlay. */
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** Called by each NPC in BeginPlay: fills in the Giver/Target pointers of quests that refer to it by ID. */
	void RegisterNPC(ACharacter_NPC* NPC);

	/** Copies all quests into the save object (with actor pointers cleared). */
	void WriteToSave(class ULangSaveGame* Save) const;

	/**
	 * Asks the API to generate a quest for this giver. Targets are other NPCs speaking the player's
	 * learning language. Calls back with false if the giver doesn't speak it, already has an active
	 * quest (or a request in flight), or there's nobody suitable to send the player to.
	 */
	void RequestQuest(ACharacter_NPC* Giver, FQuestRequestCallback Callback);

	// ── Guided quests (ULangGameSettings::bGuidedQuests) ─────────────────────

	/**
	 * If no quest is active or being generated: picks a random NPC who can give quests in the learning language
	 * (not the giver of the quest just finished, when there's a choice) and generates their quest ahead of time,
	 * not yet offered. Retries a few times if nobody suitable is around yet (e.g. NPCs still spawning).
	 * Runs at level start, when the language is chosen, and after each completed quest.
	 */
	void StartNextQuest();

	/** The quest the tracker shows: the newest active quest. False if there's none. */
	bool GetCurrentQuest(FNPCQuest& OutQuest) const;

	/** True while StartNextQuest is generating the next quest (the tracker says "Finding your next quest..."). */
	bool IsFindingNextQuest() const { return bFindingNextQuest; }

	/** The giver has handed the quest over (see FNPCQuest::bOffered). */
	void MarkOffered(int32 QuestId);

	// "Active" below means in play: not completed, and in the current learning language.

	/** The giver's active quest, if any. */
	UFUNCTION(BlueprintCallable, Category = "Quest")
	bool GetActiveQuestFromGiver(const ACharacter_NPC* Giver, FNPCQuest& OutQuest) const;

	/** All active quests (shown in the on-screen list and the journal's "In progress" section). */
	UFUNCTION(BlueprintCallable, Category = "Quest")
	TArray<FNPCQuest> GetActiveQuests() const;

	/** Which marker this NPC should show over its head right now (ready to report wins over ask me, then quest available). */
	ENPCQuestMarker GetMarkerFor(const ACharacter_NPC* NPC) const;

	/** All active quests that send the player to this NPC. */
	UFUNCTION(BlueprintCallable, Category = "Quest")
	TArray<FNPCQuest> GetActiveQuestsTargeting(const ACharacter_NPC* Target) const;

	/** Unfinished quests from other languages (shown as paused in the journal). */
	UFUNCTION(BlueprintCallable, Category = "Quest")
	TArray<FNPCQuest> GetPausedQuests() const;

	/** All completed quests, most recent first. */
	UFUNCTION(BlueprintCallable, Category = "Quest")
	TArray<FNPCQuest> GetCompletedQuests() const;

	UFUNCTION(BlueprintCallable, Category = "Quest")
	TArray<FNPCQuest> GetCompletedQuestsFromGiver(const ACharacter_NPC* Giver) const;

	UFUNCTION(BlueprintCallable, Category = "Quest")
	TArray<FNPCQuest> GetAllQuests() const { return Quests; }

	/** Active quests where this NPC is the giver or the target. */
	TArray<FNPCQuest> GetActiveQuestsInvolving(const ACharacter_NPC* NPC) const;

	/** Copy of a quest by ID (any state). False if there's no such quest. */
	UFUNCTION(BlueprintCallable, Category = "Quest")
	bool GetQuest(int32 QuestId, FNPCQuest& OutQuest) const;

	/** True if the quest is unfinished and in the current learning language. */
	bool IsInPlay(const FNPCQuest& Quest) const;

	/** Coins a quest pays on completion: CoinsPerKeyFact x number of key facts (minimum 1 fact). */
	static int32 GetCoinReward(const FNPCQuest& Quest);

	// Per-quest records shown in the journal. Both ignore INDEX_NONE (a turn that isn't about any quest).
	void AppendToLog(int32 QuestId, bool bFromPlayer, const FString& Speaker, const FString& Text);
	void AddQuestPoints(int32 QuestId, int32 Points);

	/** Target NPC has told the player the answer. */
	UFUNCTION(BlueprintCallable, Category = "Quest")
	bool MarkInformationGathered(int32 QuestId);

	/** Marks the quest completed and pays its coin reward into the player's wallet (stored on the quest). */
	UFUNCTION(BlueprintCallable, Category = "Quest")
	bool CompleteQuest(int32 QuestId);

	/**
	 * Offline matching used by the mock API: true if the message contains any (or all) of the phrases.
	 * Case-insensitive, ignores punctuation.
	 */
	static bool MessageContainsPhrases(const FString& Message, const TArray<FString>& Phrases, bool bRequireAll);

	UPROPERTY(BlueprintAssignable, Category = "Quest")
	FNPCQuestEvent OnQuestAssigned;

	UPROPERTY(BlueprintAssignable, Category = "Quest")
	FNPCQuestEvent OnQuestInformationGathered;

	UPROPERTY(BlueprintAssignable, Category = "Quest")
	FNPCQuestEvent OnQuestCompleted;

private:
	/** Pointer into Quests for in-place edits. Don't hold it across anything that adds quests (the array may reallocate). */
	FNPCQuest* FindQuest(int32 QuestId);
	/** Maps the API's target_id back to an NPC actor in this world. */
	ACharacter_NPC* FindNPCById(const FString& Id) const;
	/** The language chosen on the start screen (from ULearnerSubsystem). */
	ELearningLanguage GetLearningLanguage() const;
	/** Diagnostic: lists every NPC's language and topic count when a giver has nobody to send the player to. */
	void LogNoCandidates(const ACharacter_NPC* Giver, ELearningLanguage Learning) const;
	/** Ask the save subsystem to write soon. */
	void MarkDirty() const;

	/** Runs StartNextQuest after Delay seconds (replacing any earlier schedule). */
	void ScheduleNextQuest(float Delay);
	UFUNCTION()
	void HandleLearningLanguageChosen(ELearningLanguage NewLanguage);

	FTimerHandle NextQuestTimer;
	bool bFindingNextQuest = false;
	/** Failed StartNextQuest attempts in a row; gives up after a few (it runs again after the next quest event). */
	int32 NextQuestAttempts = 0;
	/** Giver of the most recently completed quest, so the next guided quest comes from someone else. */
	FString LastCompletedGiverId;

	/**
	 * False until OnWorldBeginPlay has restored saved quests. Saving is skipped before then, so an early
	 * save can't overwrite the file's quests with this subsystem's still-empty list.
	 */
	bool bRestored = false;

	/** Every quest this session, including completed ones. UPROPERTY so the NPC pointers inside are tracked by the garbage collector. */
	UPROPERTY()
	TArray<FNPCQuest> Quests;

	/**
	 * Givers with a quest generation request in flight. Without this, two quick messages to the same
	 * NPC could each start a request (neither sees an active quest yet) and create two quests.
	 */
	TArray<TWeakObjectPtr<ACharacter_NPC>> PendingGivers;

	/** IDs are unique per session and never reused, so "ask:3" / "report:3" always mean the same quest. */
	int32 NextQuestId = 1;
};
