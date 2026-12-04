#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "LanguageTypes.h"
#include "LearnerSubsystem.generated.h"

/** One word in the player's word bank. */
USTRUCT(BlueprintType)
struct FWordBankEntry {
	GENERATED_BODY()

	/** The dictionary form (lemma) when the API gave one, else the word as met. Normalized (lower-case, no surrounding punctuation). */
	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	FString Word;

	/** Every form of this word met so far, e.g. "chuaigh", "rachaidh" under "téigh". */
	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	TArray<FString> Forms;

	/** e.g. "verb", "noun" (from the API; empty if unknown). */
	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	FString PartOfSpeech;

	/** Verbs: the tenses / moods the player has used correctly ("present", "past", ...). Each new one scored. */
	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	TArray<FString> VerbFormsUsed;

	/** Verbs: the tenses / moods heard from NPCs. */
	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	TArray<FString> VerbFormsHeard;

	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	ELearningLanguage Language = ELearningLanguage::English;

	/** An NPC has said this word to the player. */
	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	bool bSeenFromNpc = false;

	/** The player has tapped this word in an NPC's line (earns points once). */
	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	bool bTappedFromNpc = false;

	/** The player has used this word in a sentence that passed the checks (earns points once). */
	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	bool bUsedByPlayer = false;

	// ── Training (word library) ─────────────────────────────────────────────

	/** 0 (new) to ULearnerSubsystem::MaxMastery. Right answers raise it, wrong answers lower it. */
	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	int32 Mastery = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	int32 TimesCorrect = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	int32 TimesWrong = 0;

	/** The full-mastery coin reward has been paid for this word (it's only paid once). */
	UPROPERTY(BlueprintReadOnly, Category = "Word Bank")
	bool bMasteryRewarded = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLearningLanguageChosen, ELearningLanguage, Language);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPointsChanged, int32, TotalPoints);

/**
 * The player's learning profile: chosen language, word bank and points.
 * Points are only awarded for words in the language being learned.
 *
 * Game-instance subsystem, so it survives level changes:
 *   GetGameInstance()->GetSubsystem<ULearnerSubsystem>()
 *
 * Word bank scoring (amounts set in Project Settings > Language Game):
 *   - An NPC says a word          -> added to the bank, no points (RegisterNpcWordsSeen)
 *   - Player taps an NPC's word   -> points the first time that word is tapped (RegisterNpcWordTapped)
 *   - Player uses a word           -> bigger points the first time the player uses it in a sentence
 *                                     that passed the grammar checks (RegisterPlayerWords).
 *                                     Still awarded even if the word was already seen/tapped from an NPC.
 *   - Player uses a verb in a new  -> PointsForNewVerbForm for each tense / mood of a verb the player
 *     tense / mood                    hasn't used before (present, past, future, conditional, ...).
 *
 * Words are filed under their dictionary form (lemma): "chuaigh", "téann" and "rachaidh" are all "téigh".
 * The lemmas come from the API ("word_forms", see RememberWordForms); a word the API hasn't parsed is filed
 * as written, and moves under its lemma as soon as one is known (old saves are merged the same way).
 *
 * Points are kept per language: switching from Spanish to French starts French at 0 without losing
 * the Spanish total. The word bank is per language too (see MakeKey).
 *
 * Progress is saved by ULangSaveSubsystem: this class loads its data in Initialize (ReadFromSave),
 * calls MarkDirty() whenever something changes, and hands its data over in WriteToSave.
 */
UCLASS()
class LANGGAME_API ULearnerSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** Loads saved progress. Declares a dependency so the save subsystem is initialized first. */
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	UFUNCTION(BlueprintCallable, Category = "Learner")
	void SetLearningLanguage(ELearningLanguage Language);

	UFUNCTION(BlueprintPure, Category = "Learner")
	bool HasChosenLanguage() const { return bLanguageChosen; }

	UFUNCTION(BlueprintPure, Category = "Learner")
	ELearningLanguage GetLearningLanguage() const { return LearningLanguage; }

	/** Points for the current learning language. */
	UFUNCTION(BlueprintPure, Category = "Learner")
	int32 GetPoints() const { return GetPointsFor(LearningLanguage); }

	UFUNCTION(BlueprintPure, Category = "Learner")
	int32 GetPointsFor(ELearningLanguage Language) const;

	/** Number of words in the bank for the current learning language. */
	UFUNCTION(BlueprintPure, Category = "Learner")
	int32 GetWordCount() const { return GetWordCountFor(LearningLanguage); }

	UFUNCTION(BlueprintPure, Category = "Learner")
	int32 GetWordCountFor(ELearningLanguage Language) const;

	/** Coins: one wallet shared across all languages, earned by completing quests. */
	UFUNCTION(BlueprintPure, Category = "Learner")
	int32 GetCoins() const { return Coins; }

	UFUNCTION(BlueprintCallable, Category = "Learner")
	void AddCoins(int32 Amount);

	UFUNCTION(BlueprintCallable, Category = "Learner")
	TArray<FWordBankEntry> GetWordBank(ELearningLanguage Language) const;

	/** Adds words an NPC said to the bank. No points: those come from tapping. */
	void RegisterNpcWordsSeen(const TArray<FString>& Words, ELearningLanguage Language);

	/** The player tapped a word in an NPC's line. Returns points awarded (only the first time). */
	UFUNCTION(BlueprintCallable, Category = "Learner")
	int32 RegisterNpcWordTapped(const FString& Word, ELearningLanguage Language);

	/** The player used these words in a sentence that passed the checks. Returns points awarded for first uses and new verb forms. */
	UFUNCTION(BlueprintCallable, Category = "Learner")
	int32 RegisterPlayerWords(const TArray<FString>& Words, ELearningLanguage Language);

	/** As above; OutNewVerbForms gets one line per newly used verb form, e.g. "téigh (future)". */
	int32 RegisterPlayerWordsDetailed(const TArray<FString>& Words, ELearningLanguage Language, TArray<FString>& OutNewVerbForms);

	/**
	 * Learns how the API parsed the words of a line (lemma, part of speech, verb form). Called by ULangApiSubsystem
	 * before the line's words are registered, so they're filed under their lemma. Any bank entry still filed under
	 * one of these words as written is merged into the lemma's entry.
	 */
	void RememberWordForms(const TArray<FWordForm>& Forms, ELearningLanguage Language);

	/** A word as met -> its lemma / part of speech / verb form. Unknown words are their own lemma. */
	FWordForm ResolveWord(const FString& Word, ELearningLanguage Language) const;

	/**
	 * Cached word info from the API, so each word is only looked up once.
	 * StoreWordInfo ignores info with no translation and no part of speech (e.g. the offline placeholder),
	 * so a word looked up while offline is looked up again once the API is available.
	 */
	bool FindWordInfo(const FString& Word, ELearningLanguage Language, FWordInfo& OutInfo) const;
	void StoreWordInfo(const FString& Word, ELearningLanguage Language, const FWordInfo& Info);

	/**
	 * True if the API said this token isn't a real word (see FWordInfo::bIsWord). Rejected words are removed
	 * from the bank, never added again, and shown as plain (non-tappable) text in dialogue.
	 */
	bool IsRejectedWord(const FString& Word, ELearningLanguage Language) const;

	// ── Training ────────────────────────────────────────────────────────────

	static constexpr int32 MaxMastery = 5;

	/** One word-bank entry, if the word is in the bank. */
	bool FindEntry(const FString& Word, ELearningLanguage Language, FWordBankEntry& OutEntry) const;

	/**
	 * Records a training answer. Right: mastery +1. Wrong: mastery -1 (not below 0).
	 * Self-graded answers (flashcards) can't raise mastery above FlashcardMasteryCap, so the full-mastery
	 * coin reward can only be earned through auto-graded modes.
	 * Returns coins awarded (non-zero only when the word reaches full mastery for the first time).
	 */
	int32 RecordTrainingAnswer(const FString& Word, ELearningLanguage Language, bool bCorrect, bool bSelfGraded);

	/** Words at full mastery in this language. */
	UFUNCTION(BlueprintPure, Category = "Learner")
	int32 GetMasteredCount(ELearningLanguage Language) const;

	UPROPERTY(BlueprintAssignable, Category = "Learner")
	FOnLearningLanguageChosen OnLearningLanguageChosen;

	/** Broadcast with the new total for the current learning language. */
	UPROPERTY(BlueprintAssignable, Category = "Learner")
	FOnPointsChanged OnPointsChanged;

	/** Broadcast with the new coin total. */
	UPROPERTY(BlueprintAssignable, Category = "Learner")
	FOnPointsChanged OnCoinsChanged;

	// Save support (called by ULangSaveSubsystem). ReadFromSave replaces all in-memory progress.
	void WriteToSave(class ULangSaveGame* Save) const;
	void ReadFromSave(const class ULangSaveGame* Save);

private:
	/** A bank entry under a different key would be lost by a plain re-key; this folds Src's progress into Dst. */
	static void CombineEntries(FWordBankEntry& Dst, const FWordBankEntry& Src);

	/** Ask the save subsystem to write soon. */
	void MarkDirty();
	/**
	 * Map key "<language code>:<normalized word>", e.g. "es:manzana". Including the language keeps
	 * words spelled the same in two languages (Spanish "son" / French "son") as separate entries.
	 */
	static FString MakeKey(const FString& Word, ELearningLanguage Language);
	FWordBankEntry& FindOrAddEntry(const FString& NormalizedWord, ELearningLanguage Language, bool* bOutAdded = nullptr);
	/** The lemma's entry for a word as met (created if needed), with the form recorded on it. */
	FWordBankEntry& FindOrAddLemmaEntry(const FWordForm& Form, ELearningLanguage Language, bool* bOutAdded = nullptr);
	/** Moves the entry filed under Word (as written) into Lemma's entry, combining progress. Returns true if anything moved. */
	bool MergeIntoLemma(const FString& Word, const FString& Lemma, ELearningLanguage Language);

	/** Word as met -> lemma / part of speech / verb form, keyed by MakeKey(word). Saved. */
	UPROPERTY()
	TMap<FString, FWordForm> WordForms;
	void AddPoints(ELearningLanguage Language, int32 Amount);

	/** Every word the player has met, keyed by MakeKey. */
	UPROPERTY()
	TMap<FString, FWordBankEntry> WordBank;

	/** API word info, keyed by MakeKey, so each word is looked up at most once (saved between sessions too). */
	UPROPERTY()
	TMap<FString, FWordInfo> WordInfoCache;

	UPROPERTY()
	TMap<ELearningLanguage, int32> PointsByLanguage;

	/** Keys (MakeKey) of tokens the API said aren't words. */
	UPROPERTY()
	TSet<FString> RejectedWords;

	/** Shared check for every way a word enters the bank: has a letter and hasn't been rejected. */
	bool IsAcceptableWord(const FString& NormalizedWord, ELearningLanguage Language) const;

	ELearningLanguage LearningLanguage = ELearningLanguage::English;
	bool bLanguageChosen = false;
	int32 Coins = 0;
};
