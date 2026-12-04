/*
 * NPCNameGenerator implementation. See NPCNameGenerator.h.
 */
#include "NPCNameGenerator.h"

namespace
{
	const TCHAR* EnglishWomen[] = {
		TEXT("Amy"), TEXT("Bella"), TEXT("Clara"), TEXT("Daisy"), TEXT("Ella"), TEXT("Fiona"), TEXT("Grace"), TEXT("Hannah"), TEXT("Ivy"),
		TEXT("Jess"), TEXT("Kate"), TEXT("Lucy"), TEXT("Molly"), TEXT("Nora"), TEXT("Olive"), TEXT("Polly"), TEXT("Rosie"), TEXT("Sally"),
		TEXT("Tess"), TEXT("Wendy"),
	};
	const TCHAR* EnglishMen[] = {
		TEXT("Alfie"), TEXT("Ben"), TEXT("Charlie"), TEXT("Dan"), TEXT("Eddie"), TEXT("Fred"), TEXT("George"), TEXT("Harry"), TEXT("Jack"),
		TEXT("Josh"), TEXT("Kevin"), TEXT("Leo"), TEXT("Max"), TEXT("Ned"), TEXT("Oscar"), TEXT("Pete"), TEXT("Rob"), TEXT("Sam"),
		TEXT("Tom"), TEXT("Will"),
	};
	// No gender in English adjectives: any of them suits anyone. Picked to alliterate with the name where one fits.
	const TCHAR* EnglishAdjectives[] = {
		TEXT("Amazing"), TEXT("Artful"), TEXT("Bouncy"), TEXT("Brave"), TEXT("Bubbly"), TEXT("Cheery"), TEXT("Clever"), TEXT("Cosy"),
		TEXT("Daring"), TEXT("Dreamy"), TEXT("Easy-going"), TEXT("Friendly"), TEXT("Funny"), TEXT("Gentle"), TEXT("Giggly"), TEXT("Happy"),
		TEXT("Helpful"), TEXT("Inventive"), TEXT("Jolly"), TEXT("Jumpy"), TEXT("Kind"), TEXT("Keen"), TEXT("Lively"), TEXT("Lucky"),
		TEXT("Merry"), TEXT("Mighty"), TEXT("Nifty"), TEXT("Nosy"), TEXT("Odd"), TEXT("Plucky"), TEXT("Perky"), TEXT("Rosy"), TEXT("Rowdy"),
		TEXT("Sunny"), TEXT("Sleepy"), TEXT("Tidy"), TEXT("Thrifty"), TEXT("Witty"), TEXT("Wise"),
	};

	const TCHAR* IrishWomen[] = {
		TEXT("Aoife"), TEXT("Niamh"), TEXT("Róisín"), TEXT("Síle"), TEXT("Máire"), TEXT("Siobhán"), TEXT("Gráinne"), TEXT("Orla"),
		TEXT("Clodagh"), TEXT("Saoirse"), TEXT("Áine"), TEXT("Caoimhe"), TEXT("Eimear"), TEXT("Sorcha"), TEXT("Nóra"), TEXT("Bríd"),
	};
	const TCHAR* IrishMen[] = {
		TEXT("Seán"), TEXT("Cian"), TEXT("Pádraig"), TEXT("Liam"), TEXT("Oisín"), TEXT("Darragh"), TEXT("Cathal"), TEXT("Eoin"),
		TEXT("Ciarán"), TEXT("Tadhg"), TEXT("Dónal"), TEXT("Colm"), TEXT("Rónán"), TEXT("Fionn"), TEXT("Diarmuid"), TEXT("Séamus"),
	};
	// Epithets as written after a MAN's name (the basic form); a woman's name lenites them (Lenite below).
	const TCHAR* IrishAdjectives[] = {
		TEXT("Mór"), TEXT("Beag"), TEXT("Rua"), TEXT("Dubh"), TEXT("Bán"), TEXT("Óg"), TEXT("Glic"), TEXT("Ciúin"), TEXT("Cróga"),
		TEXT("Cneasta"), TEXT("Lách"), TEXT("Cainteach"), TEXT("Fial"), TEXT("Fiosrach"), TEXT("Tapa"), TEXT("Séimh"), TEXT("Meidhreach"),
		TEXT("Stuama"), TEXT("Críonna"), TEXT("Greannmhar"), TEXT("Gealgháireach"), TEXT("Cairdiúil"),
	};

	template <int32 N>
	const TCHAR* PickFrom(FRandomStream& Stream, const TCHAR* (&List)[N])
	{
		return List[Stream.RandRange(0, N - 1)];
	}

	bool IsIrishVowel(TCHAR C)
	{
		C = FChar::ToLower(C);
		return FCString::Strchr(TEXT("aeiouáéíóú"), C) != nullptr;
	}
}

FString NPCNameGenerator::Lenite(const FString& Word)
{
	if (Word.Len() < 2)
	{
		return Word;
	}
	const TCHAR First = FChar::ToLower(Word[0]);
	const TCHAR Second = FChar::ToLower(Word[1]);
	if (Second == TEXT('h'))
	{
		return Word; // Already lenited, or 'ch' / 'sh' written that way.
	}
	const bool bLenites = FCString::Strchr(TEXT("bcdfgmpt"), First) != nullptr
		// s lenites only before a vowel or l, n, r (not sc, sm, sp, st: Stuama stays Stuama)
		|| (First == TEXT('s') && (IsIrishVowel(Second) || Second == TEXT('l') || Second == TEXT('n') || Second == TEXT('r')));
	if (!bLenites)
	{
		return Word;
	}
	return Word.Left(1) + TEXT("h") + Word.Mid(1);
}

FGeneratedNPCName NPCNameGenerator::Make(ELearningLanguage Language, bool bMale, uint32 Seed, int32 Attempt)
{
	FRandomStream Stream(static_cast<int32>(Seed + static_cast<uint32>(Attempt) * 7919u));
	FGeneratedNPCName Out;
	switch (Language)
	{
	case ELearningLanguage::English:
	{
		Out.FirstName = bMale ? PickFrom(Stream, EnglishMen) : PickFrom(Stream, EnglishWomen);
		TArray<const TCHAR*> Matching;
		for (const TCHAR* Adjective : EnglishAdjectives)
		{
			if (FChar::ToUpper(Adjective[0]) == FChar::ToUpper(Out.FirstName[0]))
			{
				Matching.Add(Adjective);
			}
		}
		const TCHAR* Adjective = Matching.Num() > 0 ? Matching[Stream.RandRange(0, Matching.Num() - 1)] : PickFrom(Stream, EnglishAdjectives);
		Out.Full = FString::Printf(TEXT("%s %s"), Adjective, *Out.FirstName);
		break;
	}
	case ELearningLanguage::Irish:
	{
		Out.FirstName = bMale ? PickFrom(Stream, IrishMen) : PickFrom(Stream, IrishWomen);
		const FString Adjective = PickFrom(Stream, IrishAdjectives);
		Out.Full = FString::Printf(TEXT("%s %s"), *Out.FirstName, *(bMale ? Adjective : Lenite(Adjective)));
		break;
	}
	default:
		break; // No generator for this language: the caller keeps its own name.
	}
	return Out;
}
