/*
 * LearnerSubsystem implementation. See LearnerSubsystem.h for the scoring rules.
 *
 * Every word coming in is normalized first (ULanguageLibrary::NormalizeWord), so "Manzana,", "manzana"
 * and "MANZANA" all land on the same entry. Each entry has three independent flags (seen / tapped / used),
 * and each kind of reward checks only its own flag, so it can only pay out once per word.
 *
 * Anything that changes progress calls MarkDirty(), which schedules a save (see ULangSaveSubsystem).
 */
#include "LearnerSubsystem.h"
#include "LangGameSettings.h"
#include "LangSaveSubsystem.h"
#include "LangSaveGame.h"

void ULearnerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Subsystems initialize in no guaranteed order; this makes sure the save file is loaded before we read it.
	if (ULangSaveSubsystem* Save = Collection.InitializeDependency<ULangSaveSubsystem>())
	{
		ReadFromSave(Save->GetData());
	}
}

void ULearnerSubsystem::SetLearningLanguage(ELearningLanguage Language)
{
	LearningLanguage = Language;
	bLanguageChosen = true;
	UE_LOG(LogTemp, Log, TEXT("[Learner] Learning %s."), *ULanguageLibrary::GetLanguageName(Language));
	OnLearningLanguageChosen.Broadcast(Language);
	OnPointsChanged.Broadcast(GetPoints()); // The displayed total changes with the language.
	MarkDirty();
}

int32 ULearnerSubsystem::GetPointsFor(ELearningLanguage Language) const
{
	const int32* Found = PointsByLanguage.Find(Language);
	return Found ? *Found : 0;
}

int32 ULearnerSubsystem::GetWordCountFor(ELearningLanguage Language) const
{
	int32 Count = 0;
	for (const TPair<FString, FWordBankEntry>& Pair : WordBank)
	{
		if (Pair.Value.Language == Language)
		{
			++Count;
		}
	}
	return Count;
}

void ULearnerSubsystem::AddCoins(int32 Amount)
{
	if (Amount > 0)
	{
		Coins += Amount;
		OnCoinsChanged.Broadcast(Coins);
		MarkDirty();
	}
}

TArray<FWordBankEntry> ULearnerSubsystem::GetWordBank(ELearningLanguage Language) const
{
	TArray<FWordBankEntry> Out;
	for (const TPair<FString, FWordBankEntry>& Pair : WordBank)
	{
		if (Pair.Value.Language == Language)
		{
			Out.Add(Pair.Value);
		}
	}
	Out.Sort([](const FWordBankEntry& A, const FWordBankEntry& B) { return A.Word < B.Word; });
	return Out;
}

// ---------------------------------------------------------------------------
// Lemmas (word_forms from the API)
// ---------------------------------------------------------------------------

void ULearnerSubsystem::RememberWordForms(const TArray<FWordForm>& Forms, ELearningLanguage Language)
{
	bool bChanged = false;
	for (const FWordForm& In : Forms)
	{
		FWordForm F = In;
		F.Word = ULanguageLibrary::NormalizeWord(In.Word);
		F.Lemma = ULanguageLibrary::NormalizeWord(In.Lemma);
		if (F.Word.IsEmpty())
		{
			continue;
		}
		if (F.Lemma.IsEmpty() || !ULanguageLibrary::HasLetter(F.Lemma))
		{
			F.Lemma = F.Word;
		}
		WordForms.Add(MakeKey(F.Word, Language), F);
		bChanged = true;
		if (F.Lemma != F.Word)
		{
			MergeIntoLemma(F.Word, F.Lemma, Language);
		}
	}
	if (bChanged)
	{
		MarkDirty();
	}
}

FWordForm ULearnerSubsystem::ResolveWord(const FString& Raw, ELearningLanguage Language) const
{
	const FString Word = ULanguageLibrary::NormalizeWord(Raw);
	const FString Key = MakeKey(Word, Language);
	if (const FWordForm* Found = WordForms.Find(Key))
	{
		return *Found;
	}
	FWordForm Out;
	Out.Word = Word;
	Out.Lemma = Word;
	// A word tapped before word_forms existed may still have its lemma in the word-info cache.
	if (const FWordInfo* Info = WordInfoCache.Find(Key))
	{
		const FString Lemma = ULanguageLibrary::NormalizeWord(Info->Lemma);
		if (!Lemma.IsEmpty() && ULanguageLibrary::HasLetter(Lemma))
		{
			Out.Lemma = Lemma;
		}
		Out.PartOfSpeech = Info->PartOfSpeech;
	}
	return Out;
}

FWordBankEntry& ULearnerSubsystem::FindOrAddLemmaEntry(const FWordForm& Form, ELearningLanguage Language, bool* bOutAdded)
{
	FWordBankEntry& Entry = FindOrAddEntry(Form.Lemma, Language, bOutAdded);
	Entry.Forms.AddUnique(Form.Word);
	if (Entry.PartOfSpeech.IsEmpty() && !Form.PartOfSpeech.IsEmpty())
	{
		Entry.PartOfSpeech = Form.PartOfSpeech;
	}
	return Entry;
}

bool ULearnerSubsystem::MergeIntoLemma(const FString& Word, const FString& Lemma, ELearningLanguage Language)
{
	const FString FromKey = MakeKey(Word, Language);
	const FWordBankEntry* From = WordBank.Find(FromKey);
	if (!From || Word == Lemma)
	{
		return false;
	}
	const FWordBankEntry Moved = *From; // copy: the map changes below
	WordBank.Remove(FromKey);
	FWordBankEntry& Dst = FindOrAddEntry(Lemma, Language);
	CombineEntries(Dst, Moved);
	Dst.Forms.AddUnique(Word);
	UE_LOG(LogTemp, Verbose, TEXT("[Learner] '%s' filed under its dictionary form '%s'."), *Word, *Lemma);
	MarkDirty();
	return true;
}

void ULearnerSubsystem::CombineEntries(FWordBankEntry& Dst, const FWordBankEntry& Src)
{
	Dst.bSeenFromNpc |= Src.bSeenFromNpc;
	Dst.bTappedFromNpc |= Src.bTappedFromNpc;
	Dst.bUsedByPlayer |= Src.bUsedByPlayer;
	Dst.bMasteryRewarded |= Src.bMasteryRewarded;
	Dst.Mastery = FMath::Max(Dst.Mastery, Src.Mastery);
	Dst.TimesCorrect += Src.TimesCorrect;
	Dst.TimesWrong += Src.TimesWrong;
	if (Dst.PartOfSpeech.IsEmpty()) Dst.PartOfSpeech = Src.PartOfSpeech;
	for (const FString& S : Src.Forms) Dst.Forms.AddUnique(S);
	for (const FString& S : Src.VerbFormsUsed) Dst.VerbFormsUsed.AddUnique(S);
	for (const FString& S : Src.VerbFormsHeard) Dst.VerbFormsHeard.AddUnique(S);
}

// ---------------------------------------------------------------------------
// Scoring
// ---------------------------------------------------------------------------

void ULearnerSubsystem::RegisterNpcWordsSeen(const TArray<FString>& Words, ELearningLanguage Language)
{
	bool bChanged = false;
	for (const FString& Raw : Words)
	{
		const FWordForm Form = ResolveWord(Raw, Language);
		if (!IsAcceptableWord(Form.Word, Language))
		{
			continue;
		}
		bool bAdded = false;
		FWordBankEntry& Entry = FindOrAddLemmaEntry(Form, Language, &bAdded);
		bChanged |= bAdded || !Entry.bSeenFromNpc;
		Entry.bSeenFromNpc = true;
		if (!Form.Form.IsEmpty() && !Entry.VerbFormsHeard.Contains(Form.Form))
		{
			Entry.VerbFormsHeard.Add(Form.Form);
			bChanged = true;
		}
	}
	if (bChanged)
	{
		MarkDirty();
	}
}

int32 ULearnerSubsystem::RegisterNpcWordTapped(const FString& Raw, ELearningLanguage Language)
{
	const FWordForm Form = ResolveWord(Raw, Language);
	if (!IsAcceptableWord(Form.Word, Language))
	{
		return 0;
	}
	// One tap reward per dictionary word: tapping "chuaigh" after "téann" pays nothing more.
	FWordBankEntry& Entry = FindOrAddLemmaEntry(Form, Language);
	Entry.bSeenFromNpc = true;
	if (Entry.bTappedFromNpc)
	{
		return 0;
	}
	Entry.bTappedFromNpc = true;

	// Words in other languages (e.g. tapping a French NPC's words while learning Spanish) still go in the
	// bank and are marked as tapped, but don't score.
	const int32 Award = (bLanguageChosen && Language == LearningLanguage) ? ULangGameSettings::Get()->PointsForTappingNpcWord : 0;
	AddPoints(Language, Award);
	MarkDirty();
	return Award;
}

// Only called by UDialogueSubsystem after the API said the whole sentence passed spelling + rule checks.
// A word repeated within one sentence only scores once, because the flag is set on its first occurrence.
int32 ULearnerSubsystem::RegisterPlayerWords(const TArray<FString>& Words, ELearningLanguage Language)
{
	TArray<FString> Ignored;
	return RegisterPlayerWordsDetailed(Words, Language, Ignored);
}

// First use of a dictionary word: PointsForPlayerFirstUse (its verb form is recorded too, no extra points).
// Afterwards, each verb form (tense / mood) the player hasn't used for that verb yet: PointsForNewVerbForm.
int32 ULearnerSubsystem::RegisterPlayerWordsDetailed(const TArray<FString>& Words, ELearningLanguage Language, TArray<FString>& OutNewVerbForms)
{
	const bool bCounts = bLanguageChosen && Language == LearningLanguage;
	const ULangGameSettings* Settings = ULangGameSettings::Get();
	int32 Total = 0;
	bool bChanged = false;
	for (const FString& Raw : Words)
	{
		const FWordForm Form = ResolveWord(Raw, Language);
		if (!IsAcceptableWord(Form.Word, Language))
		{
			continue;
		}
		FWordBankEntry& Entry = FindOrAddLemmaEntry(Form, Language);
		const bool bNewForm = !Form.Form.IsEmpty() && !Entry.VerbFormsUsed.Contains(Form.Form);
		if (!Entry.bUsedByPlayer)
		{
			Entry.bUsedByPlayer = true;
			bChanged = true;
			if (bCounts)
			{
				Total += Settings->PointsForPlayerFirstUse;
			}
		}
		else if (bNewForm && bCounts)
		{
			Total += Settings->PointsForNewVerbForm;
			OutNewVerbForms.Add(FString::Printf(TEXT("%s (%s)"), *Entry.Word, *Form.Form));
		}
		if (bNewForm)
		{
			Entry.VerbFormsUsed.Add(Form.Form);
			bChanged = true;
		}
	}
	AddPoints(Language, Total);
	if (bChanged)
	{
		MarkDirty();
	}
	return Total;
}

bool ULearnerSubsystem::FindWordInfo(const FString& Word, ELearningLanguage Language, FWordInfo& OutInfo) const
{
	if (const FWordInfo* Found = WordInfoCache.Find(MakeKey(ULanguageLibrary::NormalizeWord(Word), Language)))
	{
		OutInfo = *Found;
		return true;
	}
	return false;
}

void ULearnerSubsystem::StoreWordInfo(const FString& Word, ELearningLanguage Language, const FWordInfo& Info)
{
	const FString Key = MakeKey(ULanguageLibrary::NormalizeWord(Word), Language);

	// The API says this isn't a word: drop it from the bank and remember not to add it again.
	// (Any points already given for tapping it are kept.)
	if (!Info.bIsWord)
	{
		RejectedWords.Add(Key);
		WordBank.Remove(Key);
		WordInfoCache.Remove(Key);
		UE_LOG(LogTemp, Log, TEXT("[Learner] '%s' rejected as not a word; removed from the word bank."), *Word);
		MarkDirty();
		return;
	}

	// Don't cache placeholder info (offline mode): it would stop the real lookup ever happening.
	if (Info.Translation.IsEmpty() && Info.PartOfSpeech.IsEmpty())
	{
		return;
	}
	WordInfoCache.Add(Key, Info);

	// The lookup knows the dictionary form: file the word under it (if word_forms hadn't already).
	const FString Normalized = ULanguageLibrary::NormalizeWord(Word);
	const FString Lemma = ULanguageLibrary::NormalizeWord(Info.Lemma);
	if (!Lemma.IsEmpty() && Lemma != Normalized && ULanguageLibrary::HasLetter(Lemma) && !WordForms.Contains(Key))
	{
		FWordForm& F = WordForms.Add(Key);
		F.Word = Normalized;
		F.Lemma = Lemma;
		F.PartOfSpeech = Info.PartOfSpeech;
		MergeIntoLemma(Normalized, Lemma, Language);
	}
	MarkDirty();
}

bool ULearnerSubsystem::IsRejectedWord(const FString& Word, ELearningLanguage Language) const
{
	return RejectedWords.Contains(MakeKey(ULanguageLibrary::NormalizeWord(Word), Language));
}

bool ULearnerSubsystem::IsAcceptableWord(const FString& NormalizedWord, ELearningLanguage Language) const
{
	return !NormalizedWord.IsEmpty()
		&& ULanguageLibrary::HasLetter(NormalizedWord)
		&& !RejectedWords.Contains(MakeKey(NormalizedWord, Language));
}

// ---------------------------------------------------------------------------
// Training
// ---------------------------------------------------------------------------

bool ULearnerSubsystem::FindEntry(const FString& Word, ELearningLanguage Language, FWordBankEntry& OutEntry) const
{
	if (const FWordBankEntry* Found = WordBank.Find(MakeKey(ULanguageLibrary::NormalizeWord(Word), Language)))
	{
		OutEntry = *Found;
		return true;
	}
	return false;
}

int32 ULearnerSubsystem::RecordTrainingAnswer(const FString& Word, ELearningLanguage Language, bool bCorrect, bool bSelfGraded)
{
	FWordBankEntry* Entry = WordBank.Find(MakeKey(ULanguageLibrary::NormalizeWord(Word), Language));
	if (!Entry)
	{
		return 0;
	}

	if (bCorrect)
	{
		++Entry->TimesCorrect;
		// Flashcards can raise mastery up to the cap, but never lower a word that's already above it.
		const int32 Ceiling = bSelfGraded ? FMath::Max(Entry->Mastery, ULangGameSettings::Get()->FlashcardMasteryCap) : MaxMastery;
		Entry->Mastery = FMath::Min(Entry->Mastery + 1, FMath::Min(Ceiling, MaxMastery));
	}
	else
	{
		++Entry->TimesWrong;
		Entry->Mastery = FMath::Max(0, Entry->Mastery - 1);
	}

	int32 CoinsAwarded = 0;
	if (Entry->Mastery >= MaxMastery && !Entry->bMasteryRewarded)
	{
		// Paid once per word, ever: losing and regaining mastery doesn't pay again.
		Entry->bMasteryRewarded = true;
		CoinsAwarded = ULangGameSettings::Get()->CoinsPerMasteredWord;
		AddCoins(CoinsAwarded);
	}
	MarkDirty();
	return CoinsAwarded;
}

int32 ULearnerSubsystem::GetMasteredCount(ELearningLanguage Language) const
{
	int32 Count = 0;
	for (const TPair<FString, FWordBankEntry>& Pair : WordBank)
	{
		if (Pair.Value.Language == Language && Pair.Value.Mastery >= MaxMastery)
		{
			++Count;
		}
	}
	return Count;
}

// ---------------------------------------------------------------------------
// Save support
// ---------------------------------------------------------------------------

void ULearnerSubsystem::WriteToSave(ULangSaveGame* Save) const
{
	Save->bLanguageChosen = bLanguageChosen;
	Save->LearningLanguage = LearningLanguage;
	Save->PointsByLanguage = PointsByLanguage;
	Save->Coins = Coins;
	Save->RejectedWords = RejectedWords.Array();
	WordBank.GenerateValueArray(Save->Words);
	Save->WordInfoCache = WordInfoCache;
	Save->WordForms = WordForms;
}

void ULearnerSubsystem::ReadFromSave(const ULangSaveGame* Save)
{
	bLanguageChosen = Save->bLanguageChosen;
	LearningLanguage = Save->LearningLanguage;
	PointsByLanguage = Save->PointsByLanguage;
	Coins = Save->Coins;
	RejectedWords = TSet<FString>(Save->RejectedWords);
	WordInfoCache = Save->WordInfoCache;
	WordForms = Save->WordForms;

	// The bank is saved as a flat list; rebuild the lookup keys from each entry.
	// Saves from before lemmas existed have one entry per form: fold each into its lemma's entry where one is known.
	WordBank.Reset();
	for (const FWordBankEntry& Saved : Save->Words)
	{
		FWordBankEntry Entry = Saved;
		const FWordForm Form = ResolveWord(Entry.Word, Entry.Language);
		if (Form.Lemma != Entry.Word)
		{
			Entry.Forms.AddUnique(Entry.Word);
			Entry.Word = Form.Lemma;
		}
		if (Entry.Forms.IsEmpty())
		{
			Entry.Forms.Add(Entry.Word);
		}
		const FString Key = MakeKey(Entry.Word, Entry.Language);
		if (FWordBankEntry* Existing = WordBank.Find(Key))
		{
			CombineEntries(*Existing, Entry);
		}
		else
		{
			WordBank.Add(Key, Entry);
		}
	}
}

void ULearnerSubsystem::MarkDirty()
{
	if (ULangSaveSubsystem* Save = GetGameInstance()->GetSubsystem<ULangSaveSubsystem>())
	{
		Save->MarkDirty();
	}
}

// ---------------------------------------------------------------------------
// Internals
// ---------------------------------------------------------------------------

FString ULearnerSubsystem::MakeKey(const FString& Word, ELearningLanguage Language)
{
	return ULanguageLibrary::GetLanguageCode(Language) + TEXT(":") + Word;
}

FWordBankEntry& ULearnerSubsystem::FindOrAddEntry(const FString& NormalizedWord, ELearningLanguage Language, bool* bOutAdded)
{
	const FString Key = MakeKey(NormalizedWord, Language);
	if (FWordBankEntry* Existing = WordBank.Find(Key))
	{
		if (bOutAdded) *bOutAdded = false;
		return *Existing;
	}
	FWordBankEntry& Entry = WordBank.Add(Key);
	Entry.Word = NormalizedWord;
	Entry.Language = Language;
	if (bOutAdded) *bOutAdded = true;
	return Entry;
}

void ULearnerSubsystem::AddPoints(ELearningLanguage Language, int32 Amount)
{
	if (Amount > 0)
	{
		PointsByLanguage.FindOrAdd(Language) += Amount;
		if (Language == LearningLanguage)
		{
			OnPointsChanged.Broadcast(GetPoints());
		}
	}
}
