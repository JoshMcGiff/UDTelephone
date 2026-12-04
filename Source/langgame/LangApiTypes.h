/*
 * LangApiTypes
 *
 * C++ versions of the data exchanged with the game API (see Docs/API_CONTRACT.md).
 * ULangApiSubsystem converts between these and JSON; the rest of the game only ever sees these structs.
 *
 * USTRUCTs (with UPROPERTYs) are visible to Blueprints and the garbage collector.
 * The plain structs at the bottom (FExpectedMeaning, FDialogueRequest) are C++-only request builders.
 */
#pragma once

#include "CoreMinimal.h"
#include "NPCQuestTypes.h"
#include "LanguageTypes.h"
#include "LangApiTypes.generated.h"

class ACharacter_NPC;

/**
 * What kind of line the NPC says this turn. The game decides the beat (and any quest
 * state change) first; the API only words it in character.
 */
UENUM(BlueprintType)
enum class ENPCDialogueBeat : uint8 {
	Greeting,       // Anyone: hello. No quest involved.
	SmallTalk,      // Anyone: reply to the player with no quest involved.
	OfferQuest,     // Giver: "go ask {Target} about {Topic} and come back".
	QuestReminder,  // Giver: player hasn't asked the target yet.
	AwaitReport,    // Giver: player has the answer; "so, what did they say?"
	ShareAnswer,    // Target: tells the player the answer facts (quest -> InformationGathered).
	WithholdAnswer, // Target: refuses, because it dislikes the player (no state change).
	ReportAccepted, // Giver: report was correct (quest -> Completed).
	ReportPartial,  // Giver: report was partly right; asks about the missing facts.
	ReportRejected, // Giver: report was wrong.
	CorrectMistake, // Anyone: the player's sentence failed the grammar / spelling / language check. Nothing counts; asks them to try again.
	WrongQuestion,  // Target: the player asked about the topic with a changed detail ('winter camp' for 'summer camp'); says they know nothing about that.
};

/** The judge's verdict on whether a player's sentence matches an expected meaning. */
UENUM(BlueprintType)
enum class EMeaningVerdict : uint8 {
	Incorrect,
	Partial,
	Correct,
};

/** One line of conversation, kept on the NPC and sent to the API as context. */
USTRUCT(BlueprintType)
struct FDialogueTurn {
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	bool bFromPlayer = false;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	FString Text;
};

USTRUCT(BlueprintType)
struct FSpellingIssue {
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Check")
	FString Word;

	UPROPERTY(BlueprintReadOnly, Category = "Check")
	FString Suggestion;
};

USTRUCT(BlueprintType)
struct FGrammarRuleIssue {
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Check")
	FString RuleId;

	/** Explanation shown to the player. */
	UPROPERTY(BlueprintReadOnly, Category = "Check")
	FString Message;

	/** The part of the sentence the rule applies to. */
	UPROPERTY(BlueprintReadOnly, Category = "Check")
	FString Excerpt;
};

/** Judge result for one expected meaning. */
USTRUCT(BlueprintType)
struct FMeaningVerdict {
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Check")
	FString Id;

	UPROPERTY(BlueprintReadOnly, Category = "Check")
	EMeaningVerdict Verdict = EMeaningVerdict::Incorrect;

	/** Facts the player left out (for Partial). */
	UPROPERTY(BlueprintReadOnly, Category = "Check")
	TArray<FString> Missing;

	/** The words that changed the subject ('winter camp' when the quest is about the summer camp). Set means Incorrect, whatever the keywords. */
	UPROPERTY(BlueprintReadOnly, Category = "Check")
	FString Conflict;
};

/** Result of POST /input/check. */
USTRUCT(BlueprintType)
struct FInputCheckResult {
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Check")
	TArray<FSpellingIssue> Spelling;

	UPROPERTY(BlueprintReadOnly, Category = "Check")
	TArray<FGrammarRuleIssue> Rules;

	/** True if the sentence has no spelling or rule-bank errors. */
	UPROPERTY(BlueprintReadOnly, Category = "Check")
	bool bPassed = false;

	/** Normalized words in the sentence, as tokenized by the API. */
	UPROPERTY(BlueprintReadOnly, Category = "Check")
	TArray<FString> Words;

	UPROPERTY(BlueprintReadOnly, Category = "Check")
	TArray<FMeaningVerdict> Meanings;

	/** True if this came from the offline mock rather than the API. */
	UPROPERTY(BlueprintReadOnly, Category = "Check")
	bool bOffline = false;

	const FMeaningVerdict* FindMeaning(const FString& Id) const
	{
		return Meanings.FindByPredicate([&Id](const FMeaningVerdict& M) { return M.Id == Id; });
	}
};

/** Result of POST /quest/generate. */
USTRUCT(BlueprintType)
struct FGeneratedQuest {
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Quest")
	bool bHasQuest = false;

	UPROPERTY(BlueprintReadOnly, Category = "Quest")
	FString TargetId;

	UPROPERTY(BlueprintReadOnly, Category = "Quest")
	FString Topic;

	UPROPERTY(BlueprintReadOnly, Category = "Quest")
	FString AskMeaning;

	UPROPERTY(BlueprintReadOnly, Category = "Quest")
	FString AnswerFacts;

	UPROPERTY(BlueprintReadOnly, Category = "Quest")
	TArray<FString> KeyFacts;

	/** Offline matching only. */
	UPROPERTY(BlueprintReadOnly, Category = "Quest")
	TArray<FString> AskKeywords;

	UPROPERTY(BlueprintReadOnly, Category = "Quest")
	FString Objective;

	/** The quest's key information (who asks, the informant, subject, question, answer, tense) as JSON; sent back unchanged. */
	UPROPERTY(BlueprintReadOnly, Category = "Quest")
	FString FrameJson;
};

/** One NPC line from the API: the text, its words as the API tokenized them, and their part of speech / gender for colouring. */
struct FApiLine {
	FString Reply;
	TArray<FString> Words;
	TMap<FString, FString> WordPos;
	TMap<FString, FString> WordGender;
};

/**
 * A meaning the player's sentence is judged against. Built by UDialogueSubsystem for each quest that's
 * relevant to the NPC being spoken to; the API returns one FMeaningVerdict per entry, matched by Id.
 */
struct FExpectedMeaning {
	FString Id;
	FString Meaning;

	// For the API's form check (Irish): the target's answer as they say it (first person), and who the target is.
	// Asking the target, the player must use "you" forms and the answer's tense; reporting back, "he/she" forms
	// that match the target's gender. A sentence with the right meaning but the wrong person or tense fails the
	// check (form.* rules), so the quest doesn't move on until it is right. Empty = not checked.
	FString Facts;
	FString TargetName;
	/** The target NPC's Gender ("Female" / "Male"); empty if unknown. */
	FString TargetGender;
	/** Reports only: the quest's question (AskMeaning). Details the question already gave ("in his garden") needn't be repeated. */
	FString Question;

	// Offline fallback only — never sent to the API.
	TArray<FString> FallbackKeywords;
	bool bRequireAllKeywords = false;
};

/**
 * Everything needed to ask the API for an NPC's line. Built by UDialogueSubsystem::Speak.
 * NPC is a raw pointer because the request is turned into JSON immediately, while the NPC is still alive;
 * nothing holds on to it afterwards.
 */
struct FDialogueRequest {
	ACharacter_NPC* NPC = nullptr;
	ENPCDialogueBeat Beat = ENPCDialogueBeat::Greeting;
	TOptional<FNPCQuest> Quest;
	FString PlayerMessage;
	TArray<FString> MissingFacts;
	TOptional<FInputCheckResult> InputFeedback;
};
