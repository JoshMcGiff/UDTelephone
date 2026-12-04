#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "LangGameSettings.generated.h"

/**
 * Project Settings > Game > Language Game.
 * Saved to Config/DefaultGame.ini.
 *
 * Global tuning values in one place, rather than copied onto every NPC or widget.
 * Read from anywhere with ULangGameSettings::Get()->SomeValue. GetDefault returns the single
 * shared settings object, so this is cheap to call often.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Language Game"))
class LANGGAME_API ULangGameSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	ULangGameSettings() { CategoryName = TEXT("Game"); }

	static const ULangGameSettings* Get() { return GetDefault<ULangGameSettings>(); }

	// ── API ──────────────────────────────────────────────────────────────────

	/** Base URL of the game API (see Docs/API_CONTRACT.md). */
	UPROPERTY(Config, EditAnywhere, Category = "API")
	FString ApiBaseUrl = TEXT("http://127.0.0.1:8000");

	UPROPERTY(Config, EditAnywhere, Category = "API", meta = (ClampMin = "1"))
	float RequestTimeoutSeconds = 60.f;

	/** Use built-in offline responses (scripted lines, keyword matching) instead of calling the API. */
	UPROPERTY(Config, EditAnywhere, Category = "API")
	bool bUseMockApi = true;

	/** If an API call fails, fall back to the offline response instead of failing the turn. */
	UPROPERTY(Config, EditAnywhere, Category = "API")
	bool bFallbackToMockOnError = true;

	// ── NPC memory ───────────────────────────────────────────────────────────
	// Each NPC stores up to MaxHistoryTurns lines (set per NPC, default 200) and a running summary.
	// Only the most recent lines are sent with each reply, to keep requests fast and within the model's
	// context window; the summary carries everything older.

	/** How many of the most recent lines are sent with each /dialogue/reply request. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC Memory", meta = (ClampMin = "0", ClampMax = "200"))
	int32 HistoryLinesSentToApi = 20;

	/** Ask the API to keep a running summary of each NPC's conversations with the player. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC Memory")
	bool bEnableMemorySummaries = true;

	/**
	 * Besides updating when a conversation ends, the summary also updates mid-conversation once this many
	 * new lines have built up, so a very long conversation doesn't go unsummarized.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "NPC Memory", meta = (ClampMin = "2", EditCondition = "bEnableMemorySummaries"))
	int32 SummarizeEveryLines = 40;

	// ── Word bank ────────────────────────────────────────────────────────────

	/** Points for tapping a word an NPC said, the first time that word is tapped. */
	UPROPERTY(Config, EditAnywhere, Category = "Word Bank")
	int32 PointsForTappingNpcWord = 5;

	/** Points for the player using a word for the first time in a sentence that passes the grammar checks. */
	UPROPERTY(Config, EditAnywhere, Category = "Word Bank")
	int32 PointsForPlayerFirstUse = 15;

	/**
	 * Points for using a verb in a tense / mood the player hasn't used it in before (present, past, future, conditional, ...),
	 * in a sentence that passes the grammar checks. The first use of a verb earns PointsForPlayerFirstUse instead;
	 * every further new form of the same verb earns this. Words are filed under their dictionary form (lemma).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Word Bank")
	int32 PointsForNewVerbForm = 10;

	// ── Word library training ───────────────────────────────────────────────

	/** Words per training session (fewer if fewer words have translations). */
	UPROPERTY(Config, EditAnywhere, Category = "Word Library", meta = (ClampMin = "1", ClampMax = "50"))
	int32 TrainingSessionLength = 10;

	/** Coins paid when a word first reaches full mastery (5/5). Paid once per word. */
	UPROPERTY(Config, EditAnywhere, Category = "Word Library", meta = (ClampMin = "0"))
	int32 CoinsPerMasteredWord = 5;

	/**
	 * Highest mastery flashcards can reach. Flashcards are self-graded ("I knew it"), so they stop short of
	 * full mastery; the last levels (and the coin reward) need multiple choice or typed recall.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Word Library", meta = (ClampMin = "0", ClampMax = "5"))
	int32 FlashcardMasteryCap = 3;

	// ── Quests ───────────────────────────────────────────────────────────────

	/**
	 * Coins for completing a quest, per key fact the player had to report back (the quest's answer keywords).
	 * A quest with 3 key facts pays 3x this. Quests with no listed key facts count as 1.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Quests", meta = (ClampMin = "0"))
	int32 CoinsPerKeyFact = 10;

	/**
	 * One quest at a time, picked by the game: at the start (and after each completed quest) a random NPC who
	 * can give quests is chosen and their quest generated, and the tracker says "Talk to X, ask Y, tell X".
	 * While a quest is active, other NPCs don't hand out more. Off = any NPC offers a quest when talked to.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Quests")
	bool bGuidedQuests = true;

	/**
	 * Generate a quest's main lines (the giver's offer, the target's answer, the giver asking for the report) in the
	 * background as soon as the quest is created, instead of when the player talks to the NPC. See
	 * UDialogueSubsystem::PrepareQuestLines.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Quests")
	bool bPrepareQuestLines = true;

	/** NPCs whose DispositionScore is at or below this refuse to share what they know for quests. */
	UPROPERTY(Config, EditAnywhere, Category = "Quests", meta = (ClampMin = "-100", ClampMax = "100"))
	float MinDispositionScoreToShare = -20.f;
};
