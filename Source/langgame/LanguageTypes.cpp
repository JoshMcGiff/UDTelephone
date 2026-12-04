/*
 * LanguageTypes implementation: language name/code tables and word normalization.
 * Source files are UTF-8; Unreal's build tool always compiles with /utf-8, so accented characters
 * in string literals (e.g. "Español") are safe. Save this file as UTF-8 if your editor asks.
 */
#include "LanguageTypes.h"

FString ULanguageLibrary::GetLanguageCode(ELearningLanguage Language)
{
	switch (Language)
	{
	case ELearningLanguage::English: return TEXT("en");
	case ELearningLanguage::Irish:   return TEXT("ga");
	case ELearningLanguage::French:  return TEXT("fr");
	case ELearningLanguage::German:  return TEXT("de");
	case ELearningLanguage::Spanish: return TEXT("es");
	}
	return TEXT("en");
}

FString ULanguageLibrary::GetLanguageName(ELearningLanguage Language)
{
	switch (Language)
	{
	case ELearningLanguage::English: return TEXT("English");
	case ELearningLanguage::Irish:   return TEXT("Irish");
	case ELearningLanguage::French:  return TEXT("French");
	case ELearningLanguage::German:  return TEXT("German");
	case ELearningLanguage::Spanish: return TEXT("Spanish");
	}
	return TEXT("English");
}

FString ULanguageLibrary::GetLanguageNativeName(ELearningLanguage Language)
{
	switch (Language)
	{
	case ELearningLanguage::English: return TEXT("English");
	case ELearningLanguage::Irish:   return TEXT("Gaeilge");
	case ELearningLanguage::French:  return TEXT("Français");
	case ELearningLanguage::German:  return TEXT("Deutsch");
	case ELearningLanguage::Spanish: return TEXT("Español");
	}
	return TEXT("English");
}

FString ULanguageLibrary::GetFillerLine(ELearningLanguage Language, bool bOpening)
{
	// Kept short and neutral so they fit any NPC, mood and quest beat.
	static const TMap<ELearningLanguage, TArray<FString>> Openings = {
		{ ELearningLanguage::English, { TEXT("Oh, hello there..."), TEXT("Hm? Oh, hi..."), TEXT("Ah, one moment..."), TEXT("Well now...") } },
		{ ELearningLanguage::Irish,   { TEXT("Ó, dia duit..."), TEXT("Á, fan nóiméad..."), TEXT("Bhuel anois..."), TEXT("Hm? Ó..."), } },
		{ ELearningLanguage::French,  { TEXT("Oh, bonjour..."), TEXT("Ah, un instant..."), TEXT("Tiens, tiens..."), TEXT("Hm ? Oh...") } },
		{ ELearningLanguage::German,  { TEXT("Oh, hallo..."), TEXT("Ah, einen Moment..."), TEXT("Na so was..."), TEXT("Hm? Oh...") } },
		{ ELearningLanguage::Spanish, { TEXT("¡Oh, hola!..."), TEXT("Ah, un momento..."), TEXT("Vaya, vaya..."), TEXT("¿Mm? Oh...") } },
	};
	static const TMap<ELearningLanguage, TArray<FString>> Thinking = {
		{ ELearningLanguage::English, { TEXT("Hmm..."), TEXT("Let me think..."), TEXT("Ah, well..."), TEXT("Good question..."), TEXT("Right, so...") } },
		{ ELearningLanguage::Irish,   { TEXT("Hmm..."), TEXT("Fan nóiméad..."), TEXT("Bhuel..."), TEXT("Ceist mhaith..."), TEXT("Lig dom smaoineamh...") } },
		{ ELearningLanguage::French,  { TEXT("Hmm..."), TEXT("Voyons voir..."), TEXT("Laisse-moi réfléchir..."), TEXT("Bonne question..."), TEXT("Eh bien...") } },
		{ ELearningLanguage::German,  { TEXT("Hmm..."), TEXT("Lass mich überlegen..."), TEXT("Also..."), TEXT("Gute Frage..."), TEXT("Na ja...") } },
		{ ELearningLanguage::Spanish, { TEXT("Mmm..."), TEXT("Déjame pensar..."), TEXT("Bueno..."), TEXT("Buena pregunta..."), TEXT("A ver...") } },
	};
	const TArray<FString>* Lines = (bOpening ? Openings : Thinking).Find(Language);
	if (!Lines || Lines->IsEmpty())
	{
		return TEXT("...");
	}
	return (*Lines)[FMath::RandRange(0, Lines->Num() - 1)];
}

TArray<ELearningLanguage> ULanguageLibrary::GetAllLanguages()
{
	return {
		ELearningLanguage::English,
		ELearningLanguage::Irish,
		ELearningLanguage::French,
		ELearningLanguage::German,
		ELearningLanguage::Spanish,
	};
}

// Trims non-alphanumeric characters from both ends, then lower-cases.
// FChar::IsAlnum is Unicode-aware, so accented letters (é, ñ, á) count as letters and are kept.
// Only the edges are trimmed, so internal apostrophes/hyphens survive: "l'église" stays one word.
FString ULanguageLibrary::NormalizeWord(const FString& Word)
{
	int32 Start = 0;
	int32 End = Word.Len();
	while (Start < End && !FChar::IsAlnum(Word[Start])) ++Start;
	while (End > Start && !FChar::IsAlnum(Word[End - 1])) --End;
	return Word.Mid(Start, End - Start).ToLower();
}

bool ULanguageLibrary::HasLetter(const FString& Text)
{
	for (TCHAR C : Text)
	{
		if (FChar::IsAlpha(C))
		{
			return true;
		}
	}
	return false;
}

// Simple whitespace split + normalize. Good enough as a fallback, but it doesn't understand
// language-specific rules (e.g. French elision "l'église" or German compounds), which is why the
// API's own "words" list is preferred whenever it's available.
TArray<FString> ULanguageLibrary::TokenizeWords(const FString& Text)
{
	TArray<FString> Chunks;
	Text.ParseIntoArrayWS(Chunks);

	TArray<FString> Words;
	for (const FString& Chunk : Chunks)
	{
		FString Word = NormalizeWord(Chunk);
		if (!Word.IsEmpty())
		{
			Words.Add(MoveTemp(Word));
		}
	}
	return Words;
}
