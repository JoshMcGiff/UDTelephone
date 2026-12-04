/*
 * LanguageTypes
 *
 * Shared language definitions: the list of supported languages, word info from the API, and helpers
 * for language codes and word normalization. Used everywhere languages or words are involved.
 *
 * To add a language: add it to ELearningLanguage, then add a case to each switch in LanguageTypes.cpp
 * and add it to GetAllLanguages(). The picker and the API requests pick it up automatically.
 */
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "LanguageTypes.generated.h"

/** Languages the player can choose to learn, and that NPCs can speak. */
UENUM(BlueprintType)
enum class ELearningLanguage : uint8 {
	English UMETA(DisplayName = "English"),
	Irish UMETA(DisplayName = "Irish"),
	French UMETA(DisplayName = "French"),
	German UMETA(DisplayName = "German"),
	Spanish UMETA(DisplayName = "Spanish"),
};

/**
 * One word of a line as the API parsed it ("word_forms" in /dialogue/reply and /input/check):
 * e.g. { Word "chuaigh", Lemma "téigh", PartOfSpeech "verb", Form "past" }.
 * The word bank is filed under the Lemma; each new verb Form the player uses scores.
 */
USTRUCT(BlueprintType)
struct FWordForm {
	GENERATED_BODY()

	/** As it appeared (normalized). */
	UPROPERTY(BlueprintReadOnly, Category = "Word")
	FString Word;

	/** Dictionary form (normalized); the word itself if the API didn't know. */
	UPROPERTY(BlueprintReadOnly, Category = "Word")
	FString Lemma;

	UPROPERTY(BlueprintReadOnly, Category = "Word")
	FString PartOfSpeech;

	/** Verbs only: "present", "past", "future", "conditional", "imperative", "past habitual", "imperfect", "present subjunctive", ... */
	UPROPERTY(BlueprintReadOnly, Category = "Word")
	FString Form;
};

/** Grammatical information about a word, provided by the API. */
USTRUCT(BlueprintType)
struct FWordInfo {
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Word")
	FString Word;

	/** Dictionary form, e.g. "ir" for "voy". */
	UPROPERTY(BlueprintReadOnly, Category = "Word")
	FString Lemma;

	/** e.g. "noun", "verb", "adjective". */
	UPROPERTY(BlueprintReadOnly, Category = "Word")
	FString PartOfSpeech;

	/** Translation into English. */
	UPROPERTY(BlueprintReadOnly, Category = "Word")
	FString Translation;

	/** Grammatical gender, if the word has one ("masculine", "feminine", ...). */
	UPROPERTY(BlueprintReadOnly, Category = "Word")
	FString Gender;

	/** Anything else worth showing: tense, person, plural form, etc. */
	UPROPERTY(BlueprintReadOnly, Category = "Word")
	FString Notes;

	/**
	 * False if the API says this isn't a real word in the language (a name, a typo, a stray English word).
	 * The game then removes it from the word bank and won't add it again. Optional in the API: absent = true.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Word")
	bool bIsWord = true;
};

/**
 * Static helpers, also callable from Blueprints (Blueprint Function Library).
 * Call from C++ as ULanguageLibrary::GetLanguageCode(...) etc.
 */
UCLASS()
class LANGGAME_API ULanguageLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** ISO 639-1 code sent to the API: "en", "ga", "fr", "de", "es". */
	UFUNCTION(BlueprintPure, Category = "Language")
	static FString GetLanguageCode(ELearningLanguage Language);

	/** English name, e.g. "Irish". */
	UFUNCTION(BlueprintPure, Category = "Language")
	static FString GetLanguageName(ELearningLanguage Language);

	/** Name in the language itself, e.g. "Gaeilge". */
	UFUNCTION(BlueprintPure, Category = "Language")
	static FString GetLanguageNativeName(ELearningLanguage Language);

	/**
	 * A short random filler an NPC "says" while its real line is being generated, in that language:
	 * a greeting-style one when a conversation opens ("Oh, hello there..."), otherwise a thinking one ("Hmm, let me think...").
	 */
	UFUNCTION(BlueprintPure, Category = "Language")
	static FString GetFillerLine(ELearningLanguage Language, bool bOpening);

	static TArray<ELearningLanguage> GetAllLanguages();

	/** Lower-cases a word and strips surrounding punctuation ("¿Dónde" -> "dónde"). Internal apostrophes/hyphens are kept. */
	UFUNCTION(BlueprintPure, Category = "Language")
	static FString NormalizeWord(const FString& Word);

	/** True if the text contains at least one letter (so "3", "--" or "..." don't count as words). */
	UFUNCTION(BlueprintPure, Category = "Language")
	static bool HasLetter(const FString& Text);

	/** Splits a sentence into normalized words. Used when the API doesn't return its own tokenization. */
	UFUNCTION(BlueprintPure, Category = "Language")
	static TArray<FString> TokenizeWords(const FString& Text);
};
