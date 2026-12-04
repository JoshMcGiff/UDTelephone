#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "LangApiTypes.h"
#include "LangApiSubsystem.generated.h"

class ACharacter_NPC;
class FJsonObject;

/**
 * HTTP client for the game API (see Docs/API_CONTRACT.md).
 *
 * This is the only class that talks to the network. Everything else calls one of the four typed
 * functions below and gets a typed result back; none of the rest of the game deals with JSON or HTTP.
 *
 * It's a *game-instance* subsystem (one per play session, survives level changes):
 *   GetGameInstance()->GetSubsystem<ULangApiSubsystem>()
 *
 * Every call has an offline "mock" equivalent built from data authored on the NPCs
 * (KnownTopics, DialogueLines, keyword matching). It's used when bUseMockApi is set
 * in Project Settings > Language Game, and as a fallback when a request fails.
 *
 * Callbacks always run on the game thread, and never synchronously inside the call.
 * (So callers can safely do "show '...' then call the API" without the reply arriving first.)
 *
 * The API is stateless from the game's point of view: every request carries all the context it needs
 * (NPC persona, quest, conversation history), so the API doesn't need to remember anything between calls.
 */
UCLASS()
class LANGGAME_API ULangApiSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FQuestCallback    = TFunction<void(const FGeneratedQuest& Quest)>;
	using FCheckCallback    = TFunction<void(bool bSucceeded, const FInputCheckResult& Result)>;
	/**
	 * Words = the reply's vocabulary as tokenized by the API (optional "words" field; empty if not provided).
	 * WordPos = word -> part of speech ("noun", "verb", ...) from the optional "word_forms" field (a contract extension).
	 * WordGender = word -> "masculine" / "feminine" / "neuter" for nouns, and for adjectives the gender of the noun they
	 * describe (also from "word_forms"; only words that have one).
	 * Emotion = the API's body-language pick for the line (optional "emotion" field, one of the request's
	 * "emotions"; empty if not provided). See ACharacter_NPC::EmoteFromApiName.
	 */
	using FReplyCallback    = TFunction<void(bool bSucceeded, const FString& Reply, const TArray<FString>& Words, const TMap<FString, FString>& WordPos, const TMap<FString, FString>& WordGender, const FString& Emotion)>;
	using FWordInfoCallback = TFunction<void(bool bSucceeded, const FWordInfo& Info)>;
	using FLineWordsCallback = TFunction<void(bool bSucceeded, const TArray<FWordInfo>& Infos)>;
	using FSummaryCallback  = TFunction<void(bool bSucceeded, const FString& Summary)>;

	/** POST /quest/generate — who to talk to, what to ask, what the answer is. */
	void GenerateQuest(ACharacter_NPC* Giver, const TArray<ACharacter_NPC*>& Candidates,
		const TArray<FNPCQuest>& Completed, ELearningLanguage Language, FQuestCallback Callback);

	/** POST /input/check — spell check, rule bank and LLM-as-a-judge meaning check. */
	void CheckInput(ELearningLanguage Language, const FString& Text,
		const TArray<FExpectedMeaning>& Expected, FCheckCallback Callback);

	/** POST /dialogue/reply — the NPC's in-character line for this beat. */
	void GenerateReply(const FDialogueRequest& Request, FReplyCallback Callback);

	/**
	 * POST /quest/lines — every line of a quest that doesn't depend on what the player says (offer, reminder, "what did they say?",
	 * thanks, "that's not right", and the informant's answer), written in ONE model call. Beats the API didn't return are missing
	 * from the map. bSucceeded is false offline / on error (the lines are then generated live).
	 */
	using FQuestLinesCallback = TFunction<void(bool bSucceeded, const TMap<ENPCDialogueBeat, FApiLine>& Lines)>;
	void GenerateQuestLines(const FNPCQuest& Quest, const ACharacter_NPC* Giver, FQuestLinesCallback Callback);

	/** POST /words/info — grammatical info for a tapped word. */
	void GetWordInfo(ELearningLanguage Language, const FString& Word, const FString& Context, FWordInfoCallback Callback);

	/** POST /words/line — info for all of a line's words in one model call (prefetched when the line appears, so taps are instant). */
	void GetLineWordsInfo(ELearningLanguage Language, const TArray<FString>& Words, const FString& Context, FLineWordsCallback Callback);

	/**
	 * POST /memory/summarize — folds new conversation lines into the NPC's running memory summary.
	 * Mock mode has no model to summarize with, so it returns the previous summary unchanged.
	 */
	void SummarizeMemory(const ACharacter_NPC* NPC, const FString& PreviousSummary,
		const TArray<FDialogueTurn>& NewLines, FSummaryCallback Callback);

	/**
	 * Every NPC name in the world, split into parts ("Aoife Ní Bhriain" -> "Aoife", "Bhriain"), for the API's optional
	 * "names" field. Surname particles (Ní, Mac, Ó, de...) are left out: the API drops every listed word from the
	 * spell check and word list, and "ní" / "mac" are also ordinary Irish words.
	 */
	TArray<FString> GetKnownNames() const;
	/**
	 * Capitalises any known name the player typed in lower case ("jimothan" -> "Jimothan"). Whole words only, and the
	 * fadas must match, so ordinary words like "sean" (old) aren't turned into "Seán". English text is left alone.
	 */
	FString RestoreNameCase(const FString& Text, ELearningLanguage Language) const;

	// JSON builders for the shared objects in the API contract ("Npc", "Quest", beat names).
	static TSharedRef<FJsonObject> NpcToJson(const ACharacter_NPC* NPC);
	static TSharedRef<FJsonObject> QuestToJson(const FNPCQuest& Quest);
	static FString BeatToString(ENPCDialogueBeat Beat);

private:
	/**
	 * Sends Body to ApiBaseUrl + Path and calls OnDone with the parsed JSON body, or nullptr on any failure
	 * (couldn't connect, timeout, non-2xx status, or the body wasn't a JSON object). Failures are logged as [API].
	 */
	void PostJson(const FString& Path, const TSharedRef<FJsonObject>& Body, TFunction<void(TSharedPtr<FJsonObject>)> OnDone);

	static bool UseMock();
	static bool FallbackOnError();

	/** Hands the API's "word_forms" (lemma / verb form per word) to the word bank. */
	void RememberWordForms(const TArray<FWordForm>& Forms, ELearningLanguage Language) const;

	// Offline responses. Each mirrors one endpoint using only data authored in the editor.
	// They're computed *before* a real request is sent, so a fallback is ready if the request fails
	// and never has to touch NPC actors later (they might be gone by then).
	static FGeneratedQuest MockGenerateQuest(const ACharacter_NPC* Giver, const TArray<ACharacter_NPC*>& Candidates, const TArray<FNPCQuest>& Completed);
	static FInputCheckResult MockCheckInput(const FString& Text, const TArray<FExpectedMeaning>& Expected, bool bAssumePassed);
	static FString MockReply(const FDialogueRequest& Request);
	static FWordInfo MockWordInfo(const FString& Word);
};
