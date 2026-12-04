/*
 * LangSaveSubsystem implementation. See LangSaveSubsystem.h for when loading and saving happen.
 */
#include "LangSaveSubsystem.h"
#include "LangSaveGame.h"
#include "LearnerSubsystem.h"
#include "QuestSubsystem.h"
#include "Character_NPC.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

const TCHAR* ULangSaveSubsystem::SlotName = TEXT("LangGameProgress");

void ULangSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		ULangSaveGame* Loaded = Cast<ULangSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex));
		if (Loaded && Loaded->Version == ULangSaveGame::CurrentVersion)
		{
			Data = Loaded;
			UE_LOG(LogTemp, Log, TEXT("[Save] Loaded progress: %d words, %d quests."), Data->Words.Num(), Data->Quests.Num());
		}
		else
		{
			// Unreadable, or written by an older layout: start fresh rather than apply half-matching data.
			UE_LOG(LogTemp, Warning, TEXT("[Save] Save file unreadable or from an older version; starting fresh."));
		}
	}

	if (!Data)
	{
		Data = NewObject<ULangSaveGame>(this);
	}
}

void ULangSaveSubsystem::Deinitialize()
{
	// Flush a save that was scheduled but hasn't run yet (e.g. play stopped on the same frame as a change).
	if (PendingSave.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PendingSave);
		PendingSave.Reset();
		SaveNow();
	}
	Super::Deinitialize();
}

bool ULangSaveSubsystem::HasChosenCharacter() const
{
	return Data && Data->bCharacterChosen;
}

ECharacterBody ULangSaveSubsystem::GetPlayerBody() const
{
	return Data ? Data->PlayerBody : ECharacterBody::Woman;
}

void ULangSaveSubsystem::SetPlayerBody(ECharacterBody Body)
{
	if (Data)
	{
		Data->PlayerBody = Body;
		Data->bCharacterChosen = true;
		MarkDirty();
	}
}

void ULangSaveSubsystem::SetPlayerCharacter(ECharacterGender Gender, const FCharacterAppearance& Look)
{
	if (Data)
	{
		Data->PlayerGender = Gender;
		Data->PlayerAppearance = Look;
		Data->PlayerBody = Look.Body == ECharacterBodyType::Man ? ECharacterBody::Man : ECharacterBody::Woman;
		Data->bCharacterChosen = true;
		MarkDirty();
	}
}

ECharacterGender ULangSaveSubsystem::GetPlayerGender() const
{
	return Data ? Data->PlayerGender : ECharacterGender::Woman;
}

FCharacterAppearance ULangSaveSubsystem::GetPlayerAppearance() const
{
	return Data ? Data->PlayerAppearance : FCharacterAppearance();
}

void ULangSaveSubsystem::MarkDirty()
{
	if (PendingSave.IsValid())
	{
		return; // Already scheduled; this change will be included.
	}
	PendingSave = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		PendingSave.Reset();
		SaveNow();
		return false; // Run once.
	}));
}

void ULangSaveSubsystem::SaveNow()
{
	if (!Data)
	{
		return;
	}

	if (ULearnerSubsystem* Learner = GetGameInstance()->GetSubsystem<ULearnerSubsystem>())
	{
		Learner->WriteToSave(Data);
	}

	// Quests and NPCs only exist while a level is running. If there's no world (e.g. during shutdown),
	// the quest/NPC data from the last save is kept as it was.
	if (UWorld* World = GetGameWorld())
	{
		if (UQuestSubsystem* Quests = World->GetSubsystem<UQuestSubsystem>())
		{
			Quests->WriteToSave(Data);
		}
		for (TActorIterator<ACharacter_NPC> It(World); It; ++It)
		{
			Data->NpcDispositions.Add(It->GetNPCId(), It->DispositionScore);

			FNPCSavedMemory& Memory = Data->NpcMemories.FindOrAdd(It->GetNPCId());
			Memory.History = It->ConversationHistory;
			Memory.Summary = It->MemorySummary;
			Memory.UnsummarizedLines = It->UnsummarizedLines;
		}
	}

	Data->Version = ULangSaveGame::CurrentVersion;
	if (!UGameplayStatics::SaveGameToSlot(Data, SlotName, UserIndex))
	{
		UE_LOG(LogTemp, Warning, TEXT("[Save] Failed to write save file."));
	}
}

void ULangSaveSubsystem::ResetProgress()
{
	if (PendingSave.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PendingSave);
		PendingSave.Reset();
	}

	UGameplayStatics::DeleteGameInSlot(SlotName, UserIndex);
	Data = NewObject<ULangSaveGame>(this);

	// Clear the learner's in-memory progress (language, words, points) by loading the empty save into it.
	if (ULearnerSubsystem* Learner = GetGameInstance()->GetSubsystem<ULearnerSubsystem>())
	{
		Learner->ReadFromSave(Data);
	}
	UE_LOG(LogTemp, Log, TEXT("[Save] Progress reset."));

	// Quests and NPC dispositions live in the level, so reload it to start them fresh.
	if (UWorld* World = GetGameWorld())
	{
		UGameplayStatics::OpenLevel(World, FName(*GetLevelName(World)));
	}
}

FString ULangSaveSubsystem::GetLevelName(const UWorld* World)
{
	// bRemovePrefixString strips the "UEDPIE_0_" prefix Play-In-Editor adds to level names.
	return World ? UGameplayStatics::GetCurrentLevelName(World, true) : FString();
}

UWorld* ULangSaveSubsystem::GetGameWorld() const
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	return (World && World->IsGameWorld()) ? World : nullptr;
}
