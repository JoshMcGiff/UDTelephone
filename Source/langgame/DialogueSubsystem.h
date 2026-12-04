/*
 * DialogueSubsystem
 *
 * The conductor of every conversation. The dialogue widget calls in here; this class calls the API
 * and the quest system in the right order and hands the widget back a finished result.
 *
 * It's a *world* subsystem (one per loaded level) because conversations involve NPC actors that only
 * exist in the current level. Access it with GetWorld()->GetSubsystem<UDialogueSubsystem>().
 *
 * The key design rule: the game decides what happens, the API only says it.
 * For each player message:
 *   1. CHECK  — API checks the sentence (spelling, rule bank, meaning judge).
 *   2. DECIDE — this class reads the verdicts, picks a "beat" (what kind of line the NPC says)
 *               and tells UQuestSubsystem to update quest state.
 *   3. SPEAK  — API writes the NPC's line for that beat, in character.
 * Because state changes in step 2, before the NPC speaks in step 3, what the player reads
 * always matches what the game recorded.
 *
 * Everything here is asynchronous (callbacks), since each API call can take seconds.
 */
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "LangApiTypes.h"
#include "DialogueSubsystem.generated.h"

class ACharacter_NPC;
class ULangApiSubsystem;
class UQuestSubsystem;
class ULearnerSubsystem;

/** Everything the UI needs after the player sends a message. */
USTRUCT(BlueprintType)
struct FPlayerMessageOutcome {
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	FString NpcReply;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	ENPCDialogueBeat Beat = ENPCDialogueBeat::SmallTalk;

	/** False if the input check couldn't be run at all. */
	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	bool bCheckSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	FInputCheckResult Check;

	/** Word bank points earned for new words in the player's sentence. */
	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	int32 PointsAwarded = 0;

	/** Verb forms the player used for the first time this turn, e.g. "téigh (future)" (part of PointsAwarded). */
	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	TArray<FString> NewVerbForms;

	/** The quest this turn was about (INDEX_NONE if none). Taps on the reply's words are credited to it. */
	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	int32 QuestId = INDEX_NONE;

	/** Coins paid out this turn (non-zero only when this turn completed a quest). */
	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	int32 CoinsAwarded = 0;

	/**
	 * What this turn did to the quest, for the chat panel (the quest tracker is hidden while talking), e.g.
	 * "Quest updated: go back and tell Teighnuh what Jeremy said." Empty if the quest didn't move.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	FString QuestUpdate;

	/**
	 * The player's words that earn points, not yet registered: UDialogueSubsystem::AwardTurnPoints registers them
	 * (filling PointsAwarded / NewVerbForms) when the reply is shown. Empty if the sentence didn't pass the checks.
	 */
	TArray<FString> WordsToRegister;
	ELearningLanguage WordsLanguage = ELearningLanguage::English;
};

/**
 * Runs a conversation turn:
 *   1. API checks the player's sentence (spelling, rule bank, meaning judge)
 *   2. Game decides what happens and updates quest state (this class + UQuestSubsystem)
 *   3. API words the NPC's reply in character
 */
UCLASS()
class LANGGAME_API UDialogueSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	using FLineCallback = TFunction<void(const FString& Line)>;
	/** Opening line plus the quest it's about (INDEX_NONE if none), so word taps can be credited to it. */
	/** QuestUpdate: as FPlayerMessageOutcome::QuestUpdate (e.g. "New quest: ..." when the opening line offers one). */
	using FOpeningCallback = TFunction<void(const FString& Line, int32 QuestId, const FString& QuestUpdate)>;
	using FOutcomeCallback = TFunction<void(const FPlayerMessageOutcome& Outcome)>;

	/** The NPC's opening line. May assign a quest. */
	void OpenConversation(ACharacter_NPC* NPC, FOpeningCallback OnLine);

	/** Handles a typed player message and produces the NPC's reply. */
	void SendPlayerMessage(ACharacter_NPC* NPC, const FString& Message, FOutcomeCallback OnOutcome);

	/**
	 * Pays the points for the player's sentence (new words, new verb forms) and credits them to the turn's quest.
	 * Called by the dialogue panel when it shows the NPC's reply, so points arrive with the result, not when the
	 * message is sent. Fills Outcome.PointsAwarded / NewVerbForms. Safe to call twice (pays once). -> points paid.
	 */
	int32 AwardTurnPoints(FPlayerMessageOutcome& Outcome);

	/**
	 * Folds the NPC's new conversation lines into its memory summary via the API.
	 * bConversationEnded = true (dialogue just closed): updates if there's anything new at all.
	 * false (mid-conversation): only once SummarizeEveryLines new lines have built up.
	 * Does nothing if summaries are disabled or an update for this NPC is already running.
	 */
	void UpdateMemorySummary(ACharacter_NPC* NPC, bool bConversationEnded);

	/**
	 * Every NPC's name, split into normalized words ("Teighnuh Plooble" -> "teighnuh", "plooble").
	 * These are names, not vocabulary, so they're kept out of the word bank and aren't tappable.
	 */
	TSet<FString> GetNameWords() const;

	/**
	 * Generates a quest's key lines in the background as soon as the quest exists, so they're ready (no wait on
	 * the model) when the player gets there:
	 *   - the giver handing the quest over (OfferQuest; guided quests that haven't been offered yet),
	 *   - the target's answer (ShareAnswer),
	 *   - the giver asking what the target said, when the player comes back (AwaitReport),
	 *   - the giver's thanks (ReportAccepted), "that's not what they said" (ReportRejected) and the reminder (QuestReminder).
	 * All of them come from ONE request (/quest/lines), so the model's live calls are left for the player's own sentences.
	 * Each prepared line is used once; after that (or if it failed) the line is generated live as before.
	 * Called by UQuestSubsystem when a quest is created, and for restored quests once both NPCs exist.
	 * Lines already prepared or in progress are skipped, so calling it again is harmless.
	 */
	void PrepareQuestLines(const FNPCQuest& Quest);

private:
	/** A line requested ahead of time by PrepareQuestLines. */
	struct FPreparedLine {
		bool bReady = false;
		bool bSucceeded = false;
		FString Reply;
		TArray<FString> Words;
		TMap<FString, FString> WordPos;
		TMap<FString, FString> WordGender;
		FString Emotion;
		/** Speak() calls that arrived while the line was still being generated (normally at most one). */
		TArray<TFunction<void(const FPreparedLine& Line)>> Waiters;
	};

	/** Key: quest ID and beat. */
	TMap<int64, FPreparedLine> PreparedLines;
	static int64 PreparedKey(int32 QuestId, ENPCDialogueBeat Beat) { return (static_cast<int64>(QuestId) << 8) | static_cast<int64>(Beat); }
	static bool IsPreparedBeat(ENPCDialogueBeat Beat)
	{
		return Beat == ENPCDialogueBeat::OfferQuest || Beat == ENPCDialogueBeat::ShareAnswer || Beat == ENPCDialogueBeat::AwaitReport
			|| Beat == ENPCDialogueBeat::ReportAccepted || Beat == ENPCDialogueBeat::ReportRejected || Beat == ENPCDialogueBeat::QuestReminder;
	}
	/** Fills a pending prepared line (bOk false: it failed, so whoever waits for it generates it live) and hands it to its waiters. */
	void FinishPrepared(int64 Key, bool bOk, const FApiLine& Line);

	/** The line has arrived (live or prepared): records it on the NPC (history, words, reaction) and passes it on. */
	void ApplyLine(ACharacter_NPC* NPC, ENPCDialogueBeat Beat, const FPreparedLine& Line, const FLineCallback& OnLine);


	/** Everything Speak() needs to request a line. Built up during the DECIDE step. */
	struct FSpeakParams {
		ENPCDialogueBeat Beat = ENPCDialogueBeat::Greeting;
		TOptional<FNPCQuest> Quest;
		FString PlayerMessage;
		TArray<FString> MissingFacts;
		TOptional<FInputCheckResult> Check;
	};

	/** SPEAK step: asks the API for the NPC's line, records it in the NPC's history, passes it on. */
	void Speak(ACharacter_NPC* NPC, const FSpeakParams& Params, FLineCallback OnLine);

	/** DECIDE step: runs once the API's check result for a player message arrives. */
	void HandleCheckedMessage(ACharacter_NPC* NPC, const FString& Message, bool bCheckSucceeded,
		const FInputCheckResult& Check, FOutcomeCallback OnOutcome);

	/**
	 * SPEAK step for a player message: gets the reply, then records the turn (player line, NPC line,
	 * points) against the quest it belongs to, and hands the finished outcome to the widget.
	 */
	void FinishTurn(ACharacter_NPC* NPC, const FSpeakParams& Params, const FPlayerMessageOutcome& Outcome, FOutcomeCallback OnOutcome);

	/**
	 * Which quest a turn belongs to, for the journal's points and dialogue log:
	 *   - the quest the beat is about (offer, reminder, answer, report), if any;
	 *   - otherwise, if the NPC is part of exactly one active quest, that quest;
	 *   - otherwise none (INDEX_NONE), e.g. small talk with an NPC who has nothing to do with a quest.
	 */
	int32 ResolveTurnQuest(const ACharacter_NPC* NPC, const TOptional<FNPCQuest>& BeatQuest) const;

	/** The chat panel's note for a beat that moves a quest along ("New quest: ...", "Quest updated: ..."); empty otherwise. */
	static FString DescribeQuestUpdate(ENPCDialogueBeat Beat, const TOptional<FNPCQuest>& Quest);

	// IDs for the "expected meanings" sent to the judge. The API echoes them back with a verdict each,
	// which is how we know which quest a sentence relates to.
	//   ask:<quest id>    — "is the player asking this NPC the question they were sent to ask?"
	//   report:<quest id> — "is the player reporting back the right answer to the quest giver?"
	static FString AskId(int32 QuestId) { return FString::Printf(TEXT("ask:%d"), QuestId); }
	static FString ReportId(int32 QuestId) { return FString::Printf(TEXT("report:%d"), QuestId); }

	ULangApiSubsystem* GetApi() const;
	UQuestSubsystem* GetQuests() const;
	ULearnerSubsystem* GetLearner() const;
};
