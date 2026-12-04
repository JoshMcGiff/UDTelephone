/*
 * QuestSubsystem implementation. See QuestSubsystem.h for the quest lifecycle and rules.
 */
#include "QuestSubsystem.h"
#include "GameSoundSubsystem.h"
#include "Character_NPC.h"
#include "LangApiSubsystem.h"
#include "DialogueSubsystem.h"
#include "LearnerSubsystem.h"
#include "LangSaveSubsystem.h"
#include "LangSaveGame.h"
#include "LangGameSettings.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	/** Lower-case, punctuation -> single spaces, trimmed. Applied to both sides of every comparison. */
	FString NormalizeForMatch(const FString& In)
	{
		FString Out;
		Out.Reserve(In.Len());
		bool bLastWasSpace = true;
		for (TCHAR C : In)
		{
			if (FChar::IsAlnum(C))
			{
				Out.AppendChar(FChar::ToLower(C));
				bLastWasSpace = false;
			}
			else if (!bLastWasSpace)
			{
				Out.AppendChar(TEXT(' '));
				bLastWasSpace = true;
			}
		}
		Out.TrimEndInline();
		return Out;
	}
}

// ---------------------------------------------------------------------------
// Assignment
// ---------------------------------------------------------------------------

/*
 * Three stages:
 *   1. Cheap checks that can fail immediately (callback runs straight away with false).
 *   2. Gather candidate targets and ask the API (or mock) to generate a quest.
 *   3. When the result arrives — possibly seconds later — re-validate everything, then create the quest.
 */
void UQuestSubsystem::RequestQuest(ACharacter_NPC* Giver, FQuestRequestCallback Callback)
{
	const ELearningLanguage Learning = GetLearningLanguage();

	// Stage 1: can this NPC give a quest at all right now?
	FNPCQuest Existing;
	if (!Giver || !Giver->bCanGiveQuests || !Giver->SpeaksLanguage(Learning)
		|| GetActiveQuestFromGiver(Giver, Existing) || PendingGivers.Contains(Giver))
	{
		Callback(false, FNPCQuest());
		return;
	}
	// Guided quests: only one at a time. (StartNextQuest only calls this when none is active or pending.)
	if (ULangGameSettings::Get()->bGuidedQuests && (GetActiveQuests().Num() > 0 || PendingGivers.Num() > 0))
	{
		Callback(false, FNPCQuest());
		return;
	}

	// Stage 2: possible targets are every other NPC who speaks the learning language.
	// TActorIterator walks all actors of that class in the world (cheap enough for a few dozen NPCs).
	TArray<ACharacter_NPC*> Candidates;
	for (TActorIterator<ACharacter_NPC> It(GetWorld()); It; ++It)
	{
		if (*It != Giver && It->SpeaksLanguage(Learning))
		{
			Candidates.Add(*It);
		}
	}
	if (Candidates.IsEmpty())
	{
		LogNoCandidates(Giver, Learning);
		Callback(false, FNPCQuest());
		return;
	}

	ULangApiSubsystem* Api = GetWorld()->GetGameInstance()->GetSubsystem<ULangApiSubsystem>();
	if (!Api)
	{
		Callback(false, FNPCQuest());
		return;
	}

	PendingGivers.Add(Giver);

	TWeakObjectPtr<UQuestSubsystem> WeakThis(this);
	TWeakObjectPtr<ACharacter_NPC> WeakGiver(Giver);
	Api->GenerateQuest(Giver, Candidates, GetCompletedQuestsFromGiver(Giver), Learning,
		[WeakThis, WeakGiver, Callback](const FGeneratedQuest& Generated)
		{
			// Stage 3. The world may have changed while we waited: the level could have unloaded,
			// the giver could have been destroyed, or (in theory) received a quest some other way.
			UQuestSubsystem* Self = WeakThis.Get();
			if (!Self)
			{
				return;
			}
			Self->PendingGivers.Remove(WeakGiver);

			ACharacter_NPC* GiverNPC = WeakGiver.Get();
			ACharacter_NPC* Target = Generated.bHasQuest ? Self->FindNPCById(Generated.TargetId) : nullptr;
			FNPCQuest AlreadyActive;
			if (!GiverNPC || !Target || Target == GiverNPC || Self->GetActiveQuestFromGiver(GiverNPC, AlreadyActive))
			{
				if (Generated.bHasQuest && !Target)
				{
					UE_LOG(LogTemp, Warning, TEXT("[Quest] API returned unknown target_id '%s'."), *Generated.TargetId);
				}
				Callback(false, FNPCQuest());
				return;
			}

			// The generated quest is mapped onto the existing FNPCQuest/FNPCTopic fields:
			//   AnswerFacts -> Topic.Answer          (what the target conveys; what the report is judged against)
			//   KeyFacts    -> Topic.AnswerKeywords  (individual facts; also the offline keyword fallback)
			FNPCQuest& Quest = Self->Quests.AddDefaulted_GetRef();
			Quest.QuestId = Self->NextQuestId++;
			Quest.Giver = GiverNPC;
			Quest.Target = Target;
			Quest.GiverId = GiverNPC->GetNPCId();
			Quest.TargetId = Target->GetNPCId();
			Quest.GiverName = GiverNPC->DisplayName;
			Quest.TargetName = Target->DisplayName;
			Quest.Language = Self->GetLearningLanguage();
			Quest.Topic.Topic = Generated.Topic;
			Quest.Topic.Answer = Generated.AnswerFacts;
			Quest.Topic.AnswerKeywords = Generated.KeyFacts;
			Quest.Topic.AskKeywords = Generated.AskKeywords;
			Quest.AskMeaning = Generated.AskMeaning;
			Quest.FrameJson = Generated.FrameJson;
			Quest.Objective = !Generated.Objective.IsEmpty()
				? Generated.Objective
				: FString::Printf(TEXT("Ask %s about \"%s\", then tell %s."), *Target->DisplayName, *Generated.Topic, *GiverNPC->DisplayName);
			Quest.State = ENPCQuestState::Assigned;

			// Copy before broadcasting: a listener could add another quest, which may reallocate
			// the Quests array and leave the Quest reference above dangling.
			const FNPCQuest Copy = Quest;
			UE_LOG(LogTemp, Log, TEXT("[Quest %d] %s -> %s about '%s'."), Copy.QuestId, *GiverNPC->DisplayName, *Target->DisplayName, *Copy.Topic.Topic);
			UGameSoundSubsystem::Play(Self, ELangSound::QuestOffered);
			Self->OnQuestAssigned.Broadcast(Copy);
			Self->MarkDirty();
			// Start writing the quest's lines now, so they're ready when the player talks to the NPCs.
			// (Before the callback: if the giver is speaking right now, its offer line then uses this request.)
			if (UDialogueSubsystem* Dialogue = Self->GetWorld()->GetSubsystem<UDialogueSubsystem>())
			{
				Dialogue->PrepareQuestLines(Copy);
			}
			Callback(true, Copy);
		});
}

void UQuestSubsystem::LogNoCandidates(const ACharacter_NPC* Giver, ELearningLanguage Learning) const
{
	UE_LOG(LogTemp, Warning, TEXT("[Quest] %s has no other %s-speaking NPCs to send the player to. NPCs in world:"),
		*Giver->DisplayName, *ULanguageLibrary::GetLanguageName(Learning));
	for (TActorIterator<ACharacter_NPC> It(GetWorld()); It; ++It)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Quest]   %s: %s, %d topic(s)"),
			*It->DisplayName, *ULanguageLibrary::GetLanguageName(It->Language), It->KnownTopics.Num());
	}
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------

// NPCs are matched by ID rather than pointer throughout, because restored quests may not have their
// pointers filled in yet (see RegisterNPC).

bool UQuestSubsystem::IsInPlay(const FNPCQuest& Quest) const
{
	return Quest.IsActive() && Quest.Language == GetLearningLanguage();
}

ENPCQuestMarker UQuestSubsystem::GetMarkerFor(const ACharacter_NPC* NPC) const
{
	if (!NPC)
	{
		return ENPCQuestMarker::None;
	}
	FNPCQuest Mine;
	const bool bHasOwnQuest = GetActiveQuestFromGiver(NPC, Mine);
	if (bHasOwnQuest && Mine.State == ENPCQuestState::InformationGathered)
	{
		return ENPCQuestMarker::ReadyToReport;
	}
	if (bHasOwnQuest && !Mine.bOffered)
	{
		return ENPCQuestMarker::QuestAvailable; // Guided quest waiting to be handed over.
	}
	for (const FNPCQuest& Quest : GetActiveQuestsTargeting(NPC))
	{
		if (Quest.State == ENPCQuestState::Assigned && IsInPlay(Quest))
		{
			return ENPCQuestMarker::AskMe;
		}
	}
	// Same cheap checks RequestQuest starts with (it may still find no target, which the marker can't know).
	const bool bGuidedBusy = ULangGameSettings::Get()->bGuidedQuests && (GetActiveQuests().Num() > 0 || PendingGivers.Num() > 0);
	if (!bHasOwnQuest && !bGuidedBusy && NPC->bCanGiveQuests && NPC->SpeaksLanguage(GetLearningLanguage()) && !PendingGivers.Contains(TWeakObjectPtr<ACharacter_NPC>(const_cast<ACharacter_NPC*>(NPC))))
	{
		return ENPCQuestMarker::QuestAvailable;
	}
	return ENPCQuestMarker::None;
}

bool UQuestSubsystem::GetActiveQuestFromGiver(const ACharacter_NPC* Giver, FNPCQuest& OutQuest) const
{
	if (!Giver)
	{
		return false;
	}
	const FString Id = Giver->GetNPCId();
	for (const FNPCQuest& Quest : Quests)
	{
		if (Quest.GiverId == Id && IsInPlay(Quest))
		{
			OutQuest = Quest;
			return true;
		}
	}
	return false;
}

TArray<FNPCQuest> UQuestSubsystem::GetActiveQuestsTargeting(const ACharacter_NPC* Target) const
{
	const FString Id = Target ? Target->GetNPCId() : FString();
	return Quests.FilterByPredicate([this, &Id](const FNPCQuest& Q) { return Q.TargetId == Id && IsInPlay(Q); });
}

TArray<FNPCQuest> UQuestSubsystem::GetActiveQuests() const
{
	return Quests.FilterByPredicate([this](const FNPCQuest& Q) { return IsInPlay(Q); });
}

TArray<FNPCQuest> UQuestSubsystem::GetActiveQuestsInvolving(const ACharacter_NPC* NPC) const
{
	const FString Id = NPC ? NPC->GetNPCId() : FString();
	return Quests.FilterByPredicate([this, &Id](const FNPCQuest& Q)
	{
		return (Q.GiverId == Id || Q.TargetId == Id) && IsInPlay(Q);
	});
}

bool UQuestSubsystem::GetQuest(int32 QuestId, FNPCQuest& OutQuest) const
{
	if (const FNPCQuest* Found = Quests.FindByPredicate([QuestId](const FNPCQuest& Q) { return Q.QuestId == QuestId; }))
	{
		OutQuest = *Found;
		return true;
	}
	return false;
}

TArray<FNPCQuest> UQuestSubsystem::GetPausedQuests() const
{
	return Quests.FilterByPredicate([this](const FNPCQuest& Q) { return Q.IsActive() && !IsInPlay(Q); });
}

TArray<FNPCQuest> UQuestSubsystem::GetCompletedQuests() const
{
	TArray<FNPCQuest> Done = Quests.FilterByPredicate([](const FNPCQuest& Q) { return !Q.IsActive(); });
	Done.Sort([](const FNPCQuest& A, const FNPCQuest& B) { return A.QuestId > B.QuestId; }); // Newest first.
	return Done;
}

TArray<FNPCQuest> UQuestSubsystem::GetCompletedQuestsFromGiver(const ACharacter_NPC* Giver) const
{
	const FString Id = Giver ? Giver->GetNPCId() : FString();
	return Quests.FilterByPredicate([&Id](const FNPCQuest& Q) { return Q.GiverId == Id && !Q.IsActive(); });
}

FNPCQuest* UQuestSubsystem::FindQuest(int32 QuestId)
{
	return Quests.FindByPredicate([QuestId](const FNPCQuest& Q) { return Q.QuestId == QuestId; });
}

ACharacter_NPC* UQuestSubsystem::FindNPCById(const FString& Id) const
{
	for (TActorIterator<ACharacter_NPC> It(GetWorld()); It; ++It)
	{
		if (It->GetNPCId() == Id)
		{
			return *It;
		}
	}
	return nullptr;
}

ELearningLanguage UQuestSubsystem::GetLearningLanguage() const
{
	const UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	const ULearnerSubsystem* Learner = GI ? GI->GetSubsystem<ULearnerSubsystem>() : nullptr;
	return Learner ? Learner->GetLearningLanguage() : ELearningLanguage::English;
}

// ---------------------------------------------------------------------------
// State changes
// ---------------------------------------------------------------------------

bool UQuestSubsystem::MarkInformationGathered(int32 QuestId)
{
	FNPCQuest* Quest = FindQuest(QuestId);
	if (!Quest || Quest->State != ENPCQuestState::Assigned)
	{
		return false;
	}
	Quest->State = ENPCQuestState::InformationGathered;
	Quest->bOffered = true; // Went straight to the target: the quest counts as handed over.
	UE_LOG(LogTemp, Log, TEXT("[Quest %d] Player heard about '%s'."), QuestId, *Quest->Topic.Topic);
	OnQuestInformationGathered.Broadcast(*Quest);
	MarkDirty();
	return true;
}

bool UQuestSubsystem::CompleteQuest(int32 QuestId)
{
	FNPCQuest* Quest = FindQuest(QuestId);
	if (!Quest || !Quest->IsActive())
	{
		return false;
	}
	Quest->State = ENPCQuestState::Completed;

	// Pay the coin reward and remember it on the quest, so the journal shows what this quest earned.
	Quest->CoinsAwarded = GetCoinReward(*Quest);
	const UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (ULearnerSubsystem* Learner = GI ? GI->GetSubsystem<ULearnerSubsystem>() : nullptr)
	{
		Learner->AddCoins(Quest->CoinsAwarded);
	}

	UE_LOG(LogTemp, Log, TEXT("[Quest %d] Completed: +%d coins."), QuestId, Quest->CoinsAwarded);
	LastCompletedGiverId = Quest->GiverId;
	UGameSoundSubsystem::Play(this, ELangSound::QuestComplete);
	OnQuestCompleted.Broadcast(*Quest);
	MarkDirty();

	// Line up the next one while the player reads the reply (they close the chat with "Finish quest").
	NextQuestAttempts = 0;
	ScheduleNextQuest(0.f); // Straight away (next tick), so it's ready by the time the player wants it.
	return true;
}

// ---------------------------------------------------------------------------
// Guided quests
// ---------------------------------------------------------------------------

void UQuestSubsystem::ScheduleNextQuest(float Delay)
{
	UWorld* World = GetWorld();
	if (!World || !ULangGameSettings::Get()->bGuidedQuests)
	{
		return;
	}
	World->GetTimerManager().SetTimer(NextQuestTimer, FTimerDelegate::CreateUObject(this, &UQuestSubsystem::StartNextQuest), FMath::Max(Delay, 0.01f), false);
}

void UQuestSubsystem::HandleLearningLanguageChosen(ELearningLanguage NewLanguage)
{
	// Quests in other languages are paused, so the new language may have no quest yet.
	NextQuestAttempts = 0;
	ScheduleNextQuest(0.f); // Straight away (next tick): the player is still on the character picker, so it's ready sooner.
}

void UQuestSubsystem::StartNextQuest()
{
	constexpr int32 MaxAttempts = 10;
	constexpr float RetrySeconds = 2.f;

	UWorld* World = GetWorld();
	if (!World || !ULangGameSettings::Get()->bGuidedQuests)
	{
		return;
	}
	if (GetActiveQuests().Num() > 0 || PendingGivers.Num() > 0)
	{
		bFindingNextQuest = false; // Already have one (e.g. restored from the save).
		return;
	}
	const UGameInstance* GI = World->GetGameInstance();
	const ULearnerSubsystem* Learner = GI ? GI->GetSubsystem<ULearnerSubsystem>() : nullptr;
	if (!Learner || !Learner->HasChosenLanguage())
	{
		bFindingNextQuest = false;
		return; // HandleLearningLanguageChosen starts it once the language is picked.
	}

	// Everyone who could hand out a quest in the learning language, in random order. The last giver goes to
	// the back, so the next quest comes from someone new whenever possible.
	const ELearningLanguage Learning = GetLearningLanguage();
	TArray<ACharacter_NPC*> Givers;
	for (TActorIterator<ACharacter_NPC> It(World); It; ++It)
	{
		if (It->bCanGiveQuests && It->SpeaksLanguage(Learning))
		{
			Givers.Add(*It);
		}
	}
	for (int32 i = Givers.Num() - 1; i > 0; --i)
	{
		Givers.Swap(i, FMath::RandRange(0, i));
	}
	Givers.StableSort([this](const ACharacter_NPC& A, const ACharacter_NPC& B)
	{
		return A.GetNPCId() != LastCompletedGiverId && B.GetNPCId() == LastCompletedGiverId;
	});

	auto Retry = [this]()
	{
		if (++NextQuestAttempts < MaxAttempts)
		{
			ScheduleNextQuest(RetrySeconds);
		}
		else
		{
			bFindingNextQuest = false;
			UE_LOG(LogTemp, Warning, TEXT("[Quest] Couldn't line up a new quest after %d tries (no NPC could give one). Talking to an NPC can still start one."), MaxAttempts);
		}
	};

	if (Givers.IsEmpty())
	{
		bFindingNextQuest = true;
		Retry(); // NPCs may still be spawning.
		return;
	}

	bFindingNextQuest = true;
	ACharacter_NPC* Giver = Givers[0];
	TWeakObjectPtr<UQuestSubsystem> WeakThis(this);
	UE_LOG(LogTemp, Log, TEXT("[Quest] Next quest: asking %s for one."), *Giver->DisplayName);
	RequestQuest(Giver, [WeakThis, Retry](bool bAssigned, const FNPCQuest& Quest)
	{
		UQuestSubsystem* Self = WeakThis.Get();
		if (!Self)
		{
			return;
		}
		if (!bAssigned)
		{
			Retry(); // Another random giver next time.
			return;
		}
		Self->bFindingNextQuest = false;
		Self->NextQuestAttempts = 0;
		if (FNPCQuest* Q = Self->FindQuest(Quest.QuestId))
		{
			Q->bOffered = false; // The giver offers it when the player comes to talk.
			Self->MarkDirty();
		}
	});
}

bool UQuestSubsystem::GetCurrentQuest(FNPCQuest& OutQuest) const
{
	const FNPCQuest* Best = nullptr;
	for (const FNPCQuest& Q : Quests)
	{
		if (IsInPlay(Q) && (!Best || Q.QuestId > Best->QuestId))
		{
			Best = &Q;
		}
	}
	if (Best)
	{
		OutQuest = *Best;
	}
	return Best != nullptr;
}

void UQuestSubsystem::MarkOffered(int32 QuestId)
{
	if (FNPCQuest* Quest = FindQuest(QuestId))
	{
		if (!Quest->bOffered)
		{
			Quest->bOffered = true;
			MarkDirty();
		}
	}
}

int32 UQuestSubsystem::GetCoinReward(const FNPCQuest& Quest)
{
	// Count only real key facts (blank entries in the editor don't count).
	int32 KeyFacts = 0;
	for (const FString& Fact : Quest.Topic.AnswerKeywords)
	{
		if (!Fact.TrimStartAndEnd().IsEmpty())
		{
			++KeyFacts;
		}
	}
	// No listed key facts means the player had to repeat the whole answer: count it as one.
	return ULangGameSettings::Get()->CoinsPerKeyFact * FMath::Max(1, KeyFacts);
}

// ---------------------------------------------------------------------------
// Per-quest records (journal)
// ---------------------------------------------------------------------------

void UQuestSubsystem::AppendToLog(int32 QuestId, bool bFromPlayer, const FString& Speaker, const FString& Text)
{
	FNPCQuest* Quest = FindQuest(QuestId);
	if (!Quest || Text.IsEmpty())
	{
		return;
	}
	FQuestLogEntry& Entry = Quest->DialogueLog.AddDefaulted_GetRef();
	Entry.bFromPlayer = bFromPlayer;
	Entry.Speaker = Speaker;
	Entry.Text = Text;

	// Cap the log so a very long conversation can't bloat the save file; the oldest lines go first.
	constexpr int32 MaxLogEntries = 200;
	if (Quest->DialogueLog.Num() > MaxLogEntries)
	{
		Quest->DialogueLog.RemoveAt(0, Quest->DialogueLog.Num() - MaxLogEntries);
	}
	MarkDirty();
}

void UQuestSubsystem::AddQuestPoints(int32 QuestId, int32 Points)
{
	FNPCQuest* Quest = FindQuest(QuestId);
	if (Quest && Points > 0)
	{
		Quest->PointsEarned += Points;
		MarkDirty();
	}
}

// ---------------------------------------------------------------------------
// Save / restore
// ---------------------------------------------------------------------------

void UQuestSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	const UGameInstance* GI = InWorld.GetGameInstance();
	const ULangSaveSubsystem* Save = GI ? GI->GetSubsystem<ULangSaveSubsystem>() : nullptr;
	const ULangSaveGame* Data = Save ? Save->GetData() : nullptr;

	// Only restore quests saved in this same level: their NPC IDs wouldn't match anything elsewhere.
	if (Data && Data->QuestsMapName == ULangSaveSubsystem::GetLevelName(&InWorld))
	{
		Quests = Data->Quests;
		NextQuestId = Data->NextQuestId;
		for (const FNPCQuest& Q : Quests)
		{
			NextQuestId = FMath::Max(NextQuestId, Q.QuestId + 1); // Never reuse an ID.
		}
		UE_LOG(LogTemp, Log, TEXT("[Quest] Restored %d quest(s) from save."), Quests.Num());
	}
	bRestored = true;

	// Guided quests: line up the first quest once the NPCs have spawned (they register in their BeginPlay,
	// which runs after this), and again whenever the player picks a language.
	if (ULearnerSubsystem* Learner = GI ? GI->GetSubsystem<ULearnerSubsystem>() : nullptr)
	{
		Learner->OnLearningLanguageChosen.AddUniqueDynamic(this, &UQuestSubsystem::HandleLearningLanguageChosen);
	}
	NextQuestAttempts = 0;
	ScheduleNextQuest(1.f);
}

void UQuestSubsystem::RegisterNPC(ACharacter_NPC* NPC)
{
	if (!NPC)
	{
		return;
	}
	const FString Id = NPC->GetNPCId();
	TArray<FNPCQuest> NowComplete;
	for (FNPCQuest& Q : Quests)
	{
		const bool bInvolved = Q.GiverId == Id || Q.TargetId == Id;
		if (Q.GiverId == Id) Q.Giver = NPC;
		if (Q.TargetId == Id) Q.Target = NPC;
		if (bInvolved && Q.Giver && Q.Target && IsInPlay(Q))
		{
			NowComplete.Add(Q);
		}
	}
	// A restored quest whose NPCs both exist now: prepare its lines (prepared lines aren't saved).
	if (UDialogueSubsystem* Dialogue = GetWorld() ? GetWorld()->GetSubsystem<UDialogueSubsystem>() : nullptr)
	{
		for (const FNPCQuest& Q : NowComplete)
		{
			Dialogue->PrepareQuestLines(Q);
		}
	}
}

void UQuestSubsystem::WriteToSave(ULangSaveGame* Save) const
{
	if (!bRestored)
	{
		return; // Level hasn't started yet; keep whatever the save already holds.
	}
	Save->QuestsMapName = ULangSaveSubsystem::GetLevelName(GetWorld());
	Save->NextQuestId = NextQuestId;
	Save->Quests = Quests;
	for (FNPCQuest& Q : Save->Quests)
	{
		// Actor pointers mean nothing in a save file; the IDs are used to reconnect them on load.
		Q.Giver = nullptr;
		Q.Target = nullptr;
	}
}

void UQuestSubsystem::MarkDirty() const
{
	const UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (ULangSaveSubsystem* Save = GI ? GI->GetSubsystem<ULangSaveSubsystem>() : nullptr)
	{
		Save->MarkDirty();
	}
}

// ---------------------------------------------------------------------------
// Offline text matching
// ---------------------------------------------------------------------------

/*
 * Crude stand-in for the API's judge, used only in mock/offline mode.
 * Both the message and each phrase are normalized (lower-case, punctuation -> spaces), then matched as
 * substrings — so "pain" would also match inside "painting". Empty phrases are ignored.
 *   bRequireAll = false: true if ANY phrase appears (used for "did they ask about the topic?")
 *   bRequireAll = true:  true if EVERY phrase appears (used for "did their report contain all key facts?")
 */
bool UQuestSubsystem::MessageContainsPhrases(const FString& Message, const TArray<FString>& Phrases, bool bRequireAll)
{
	const FString Msg = NormalizeForMatch(Message);
	bool bAnyChecked = false;
	for (const FString& Phrase : Phrases)
	{
		const FString P = NormalizeForMatch(Phrase);
		if (P.IsEmpty())
		{
			continue;
		}
		bAnyChecked = true;
		const bool bFound = Msg.Contains(P);
		if (bFound && !bRequireAll)
		{
			return true;
		}
		if (!bFound && bRequireAll)
		{
			return false;
		}
	}
	return bRequireAll && bAnyChecked;
}
