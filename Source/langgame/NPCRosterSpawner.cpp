/*
 * NPCRosterSpawner implementation. See NPCRosterSpawner.h.
 */
#include "NPCRosterSpawner.h"
#include "Character_NPC.h"
#include "LanguageTypes.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Who someone is. Behaviour is rolled from the seed (see SpawnRoster). */
	struct FRosterPerson
	{
		const TCHAR* Name;
		int32 Age;
		const TCHAR* Gender;
		const TCHAR* Occupation;
		/** Background (shapes the name and speech habits). English speakers keep this language. */
		ELearningLanguage Background;
		const TCHAR* VerbalTics;
	};

	/**
	 * The fun name each person goes by in each language (English, Irish, French, German, Spanish: ELearningLanguage
	 * order), keyed by their real name above. The name follows the language the NPC is speaking, so it reads naturally
	 * in that language and the model / translator has no reason to translate it. English speakers always speak
	 * English, so they only need the English one.
	 */
	struct FRosterNames
	{
		const TCHAR* Person;
		const TCHAR* ByLanguage[5];
	};

	const FRosterNames RosterNames[] = {
		{ TEXT("Harriet Cobb"),       { TEXT("Hearty Harriet"),       nullptr, nullptr, nullptr, nullptr } },
		{ TEXT("Tom Whitlock"),       { TEXT("Tidal Tom"),            nullptr, nullptr, nullptr, nullptr } },
		{ TEXT("Priya Lane"),         { TEXT("Bookish Priya"),        nullptr, nullptr, nullptr, nullptr } },
		{ TEXT("Oliver Marsh"),       { TEXT("Nosy Oliver"),          nullptr, nullptr, nullptr, nullptr } },
		{ TEXT("Grace Penrose"),      { TEXT("Gracious Grace"),       nullptr, nullptr, nullptr, nullptr } },

		//                               English                     Irish                       French                      German                        Spanish
		{ TEXT("Aoife Ní Bhriain"),   { TEXT("Shepherd Aoife"),     TEXT("Aoife na gCaorach"),   TEXT("Aoife la Bergère"),   TEXT("Aoife die Schäferin"),    TEXT("Aoife la Pastora") } },
		{ TEXT("Seán Ó Dálaigh"),     { TEXT("Fiddling Seán"),      TEXT("Seán na Fidle"),       TEXT("Seán le Violoneux"),  TEXT("Seán der Fiedler"),       TEXT("Seán el Violinista") } },
		{ TEXT("Niamh Nic Giolla"),   { TEXT("Kindly Niamh"),       TEXT("Niamh Chineálta"),     TEXT("Niamh la Douce"),     TEXT("Niamh die Herzliche"),    TEXT("Niamh la Bondadosa") } },
		{ TEXT("Cian Mac Aodha"),     { TEXT("Cheery Cian"),        TEXT("Cian na mBád"),        TEXT("Cian le Joyeux"),     TEXT("Cian der Fröhliche"),     TEXT("Cian el Alegre") } },
		{ TEXT("Róisín Ní Chonaill"), { TEXT("Bargain Róisín"),     TEXT("Róisín an tSiopa"),    TEXT("Róisín la Marchande"),TEXT("Róisín die Händlerin"),   TEXT("Róisín la Tendera") } },
		{ TEXT("Pádraig Ó Murchú"),   { TEXT("Wise Old Pádraig"),   TEXT("Pádraig an Phoist"),   TEXT("Pádraig le Sage"),    TEXT("Pádraig der Weise"),      TEXT("Pádraig el Sabio") } },
		{ TEXT("Élodie Marchand"),    { TEXT("Colourful Élodie"),   TEXT("Élodie na nDathanna"), TEXT("Élodie aux Couleurs"),TEXT("Élodie die Malerin"),     TEXT("Élodie la Pintora") } },
		{ TEXT("Julien Lefèvre"),     { TEXT("Gourmet Julien"),     TEXT("Julien an Chócaire"),  TEXT("Julien le Gourmand"), TEXT("Julien der Feinschmecker"),TEXT("Julien el Glotón") } },
		{ TEXT("Margot Dubois"),      { TEXT("Flowery Margot"),     TEXT("Margot na mBláthanna"),TEXT("Margot des Fleurs"),  TEXT("Margot die Blumenfee"),   TEXT("Margot de las Flores") } },
		{ TEXT("Lukas Brandt"),       { TEXT("Punctual Lukas"),     TEXT("Lukas an Chloig"),     TEXT("Lukas le Ponctuel"),  TEXT("Lukas der Pünktliche"),   TEXT("Lukas el Puntual") } },
		{ TEXT("Greta Hoffmann"),     { TEXT("Honey Greta"),        TEXT("Greta na mBeach"),     TEXT("Greta aux Abeilles"), TEXT("Greta die Bienenkönigin"),TEXT("Greta la Abejita") } },
		{ TEXT("Felix Wagner"),       { TEXT("Curious Felix"),      TEXT("Felix Fiosrach"),      TEXT("Félix le Curieux"),   TEXT("Felix der Neugierige"),   TEXT("Félix el Curioso") } },
		{ TEXT("Lucía Moreno"),       { TEXT("Salty Lucía"),        TEXT("Lucía na Farraige"),   TEXT("Lucía des Mers"),     TEXT("Lucía die Seefahrerin"),  TEXT("Lucía la Marinera") } },
		{ TEXT("Mateo Ruiz"),         { TEXT("Mellow Mateo"),       TEXT("Mateo an Ghiotáir"),   TEXT("Mateo le Tranquille"),TEXT("Mateo der Gemütliche"),   TEXT("Mateo el Tranquilo") } },
		{ TEXT("Carmen Ortega"),      { TEXT("Caring Carmen"),      TEXT("Carmen an Leighis"),   TEXT("Carmen la Guérisseuse"),TEXT("Carmen die Heilerin"),  TEXT("Carmen la Sanadora") } },
	};

	const FRosterNames* FindNames(const TCHAR* Person)
	{
		for (const FRosterNames& Entry : RosterNames)
		{
			if (FCString::Strcmp(Entry.Person, Person) == 0)
			{
				return &Entry;
			}
		}
		return nullptr;
	}

	const FRosterPerson Roster[] = {
		// English speakers: helpers who always speak English.
		{ TEXT("Harriet Cobb"),       58, TEXT("Female"), TEXT("Baker"),           ELearningLanguage::English, TEXT("Calls everyone \"love\". Often mentions what's in the oven.") },
		{ TEXT("Tom Whitlock"),       64, TEXT("Male"),   TEXT("Fisherman"),       ELearningLanguage::English, TEXT("Talks about the weather and the tides. Short, dry sentences.") },
		{ TEXT("Priya Lane"),         31, TEXT("Female"), TEXT("Librarian"),       ELearningLanguage::English, TEXT("Recommends books. Likes to explain where words come from.") },
		{ TEXT("Oliver Marsh"),       45, TEXT("Male"),   TEXT("Postmaster"),      ELearningLanguage::English, TEXT("Knows everyone's business and drops hints about it.") },
		{ TEXT("Grace Penrose"),      38, TEXT("Female"), TEXT("Teacher"),         ELearningLanguage::English, TEXT("Encouraging; praises effort and repeats key words slowly.") },

		// Irish background.
		{ TEXT("Aoife Ní Bhriain"),   27, TEXT("Female"), TEXT("Sheep farmer"),    ELearningLanguage::Irish,   TEXT("Grew up on the island. Mentions her sheep and the hills.") },
		{ TEXT("Seán Ó Dálaigh"),     70, TEXT("Male"),   TEXT("Fiddler"),         ELearningLanguage::Irish,   TEXT("Tells old stories and hums tunes between sentences.") },
		{ TEXT("Niamh Nic Giolla"),   34, TEXT("Female"), TEXT("Nurse"),           ELearningLanguage::Irish,   TEXT("Practical and kind. Asks how the player is feeling.") },
		{ TEXT("Cian Mac Aodha"),     22, TEXT("Male"),   TEXT("Boat builder"),    ELearningLanguage::Irish,   TEXT("Enthusiastic about boats and wood; uses lots of exclamations.") },
		{ TEXT("Róisín Ní Chonaill"), 49, TEXT("Female"), TEXT("Shopkeeper"),      ELearningLanguage::Irish,   TEXT("Talks prices and bargains. Remembers what the player bought.") },
		{ TEXT("Pádraig Ó Murchú"),   81, TEXT("Male"),   TEXT("Retired postman"), ELearningLanguage::Irish,   TEXT("Slow and thoughtful; compares everything to how it used to be.") },

		// French background.
		{ TEXT("Élodie Marchand"),    29, TEXT("Female"), TEXT("Painter"),         ELearningLanguage::French,  TEXT("From Brittany. Describes colours and light.") },
		{ TEXT("Julien Lefèvre"),     41, TEXT("Male"),   TEXT("Chef"),            ELearningLanguage::French,  TEXT("From Lyon. Turns every topic into food.") },
		{ TEXT("Margot Dubois"),      55, TEXT("Female"), TEXT("Gardener"),        ELearningLanguage::French,  TEXT("Names flowers and herbs. Patient and precise.") },

		// German background.
		{ TEXT("Lukas Brandt"),       52, TEXT("Male"),   TEXT("Clockmaker"),      ELearningLanguage::German,  TEXT("Punctual and exact; mentions the time often.") },
		{ TEXT("Greta Hoffmann"),     36, TEXT("Female"), TEXT("Beekeeper"),       ELearningLanguage::German,  TEXT("Calm; talks about her bees and honey.") },
		{ TEXT("Felix Wagner"),       19, TEXT("Male"),   TEXT("Student"),         ELearningLanguage::German,  TEXT("Curious; asks the player lots of questions back.") },

		// Spanish background.
		{ TEXT("Lucía Moreno"),       33, TEXT("Female"), TEXT("Sailor"),          ELearningLanguage::Spanish, TEXT("From Galicia. Lively; mentions the sea and music.") },
		{ TEXT("Mateo Ruiz"),         26, TEXT("Male"),   TEXT("Guitarist"),       ELearningLanguage::Spanish, TEXT("Relaxed; often says he'll do things \"later\".") },
		{ TEXT("Carmen Ortega"),      47, TEXT("Female"), TEXT("Doctor"),          ELearningLanguage::Spanish, TEXT("From Seville. Warm but direct; gives advice.") },
	};

	/** NPC_<letters and digits only>, e.g. "Seán Ó Dálaigh" -> NPC_SeanODalaigh. Stable, so saves find the NPC. */
	FName MakeActorName(const FString& DisplayName)
	{
		static const TMap<TCHAR, TCHAR> Plain = {
			{ TEXT('á'), TEXT('a') }, { TEXT('é'), TEXT('e') }, { TEXT('í'), TEXT('i') }, { TEXT('ó'), TEXT('o') }, { TEXT('ú'), TEXT('u') },
			{ TEXT('Á'), TEXT('A') }, { TEXT('É'), TEXT('E') }, { TEXT('Í'), TEXT('I') }, { TEXT('Ó'), TEXT('O') }, { TEXT('Ú'), TEXT('U') },
			{ TEXT('è'), TEXT('e') }, { TEXT('ñ'), TEXT('n') }, { TEXT('ü'), TEXT('u') }, { TEXT('ö'), TEXT('o') }, { TEXT('ä'), TEXT('a') },
		};
		FString Out = TEXT("NPC_");
		for (TCHAR C : DisplayName)
		{
			if (const TCHAR* Mapped = Plain.Find(C))
			{
				C = *Mapped;
			}
			if (FChar::IsAlnum(C) && C < 128)
			{
				Out.AppendChar(C);
			}
		}
		return FName(*Out);
	}

	template <typename EnumType>
	EnumType Pick(FRandomStream& Stream, std::initializer_list<EnumType> Options)
	{
		const int32 Index = Stream.RandRange(0, static_cast<int32>(Options.size()) - 1);
		return *(Options.begin() + Index);
	}
}

ANPCRosterSpawner::ANPCRosterSpawner()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	static ConstructorHelpers::FClassFinder<ACharacter_NPC> DefaultNPC(TEXT("/Game/BP_Character_NPC"));
	if (DefaultNPC.Succeeded())
	{
		NPCClass = DefaultNPC.Class;
	}
}

void ANPCRosterSpawner::BeginPlay()
{
	Super::BeginPlay();
	if (bSpawnOnBeginPlay)
	{
		TrySpawnRoster();
	}
}

void ANPCRosterSpawner::TrySpawnRoster()
{
	constexpr float RetryInterval = 0.5f;
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	const bool bBuilding = Nav && Nav->IsNavigationBeingBuilt(GetWorld());

	// While the navmesh is still building, give it a couple of seconds to cover the town, so the first tiles
	// don't end up with everybody on them. (A full rebuild of a big level takes much longer; no need to wait for that.)
	constexpr float BuildHeadStart = 3.f;
	if (IsNavmeshReady() && (!bBuilding || WaitedForNavmesh >= BuildHeadStart))
	{
		SpawnRoster();
		return;
	}
	if (WaitedForNavmesh >= MaxNavmeshWait)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Roster] Still no navmesh around %s after %.0f seconds; nobody spawned. Check that a NavMeshBoundsVolume covers it (press P in the viewport)."),
			*GetName(), WaitedForNavmesh);
		return;
	}
	WaitedForNavmesh += RetryInterval;
	GetWorldTimerManager().SetTimer(SpawnTimer, this, &ANPCRosterSpawner::TrySpawnRoster, RetryInterval, false);
}

bool ANPCRosterSpawner::IsNavmeshReady() const
{
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!Nav)
	{
		return true; // No navigation in this level: FindSpawnPoint uses a circle instead.
	}
	FNavLocation Point;
	return Nav->GetRandomReachablePointInRadius(GetActorLocation(), SpawnRadius, Point);
}

bool ANPCRosterSpawner::FindSpawnPoint(FRandomStream& Stream, const TArray<FVector>& Taken, FVector& OutPoint) const
{
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	for (int32 Attempt = 0; Attempt < 12; ++Attempt)
	{
		FVector Candidate;
		if (Nav)
		{
			FNavLocation NavPoint;
			if (!Nav->GetRandomReachablePointInRadius(GetActorLocation(), SpawnRadius, NavPoint))
			{
				continue;
			}
			Candidate = NavPoint.Location;
		}
		else
		{
			// No navmesh: a random point on a circle around the spawner, at the spawner's height.
			const float Angle = Stream.FRandRange(0.f, 2.f * PI);
			const float Distance = Stream.FRandRange(0.f, SpawnRadius);
			Candidate = GetActorLocation() + FVector(FMath::Cos(Angle) * Distance, FMath::Sin(Angle) * Distance, 0.f);
		}

		const bool bTooClose = Taken.ContainsByPredicate([&](const FVector& Other) { return FVector::Dist2D(Other, Candidate) < MinSpacing; });
		if (!bTooClose || Attempt == 11)
		{
			OutPoint = Candidate;
			return true;
		}
	}
	return false;
}

void ANPCRosterSpawner::SpawnRoster()
{
	UWorld* World = GetWorld();
	if (!World || !NPCClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Roster] No NPC class set on %s; nothing spawned."), *GetName());
		return;
	}

	FRandomStream Stream(Seed);
	// Positions use their own stream, so where people stand never changes who they are.
	FRandomStream PlaceStream(Seed + 7919);
	TArray<FVector> Taken;
	int32 Spawned = 0;

	for (const FRosterPerson& Person : Roster)
	{
		// Roll every value even for skipped people, so one NPC being skipped doesn't change the others.
		const ENPCTemperament Temperament = Pick(Stream, { ENPCTemperament::Melancholic, ENPCTemperament::Phlegmatic, ENPCTemperament::Sanguine,
			ENPCTemperament::Choleric, ENPCTemperament::Stoic, ENPCTemperament::Erratic });
		const ENPCFormality Formality = Pick(Stream, { ENPCFormality::Casual, ENPCFormality::Casual, ENPCFormality::Neutral, ENPCFormality::Neutral,
			ENPCFormality::Formal, ENPCFormality::Crude, ENPCFormality::Scholarly });
		// Mostly easy: the demo's players are beginners.
		const ENPCLanguageDifficulty Difficulty = Pick(Stream, { ENPCLanguageDifficulty::Simple, ENPCLanguageDifficulty::Simple, ENPCLanguageDifficulty::Simple,
			ENPCLanguageDifficulty::Everyday, ENPCLanguageDifficulty::Everyday, ENPCLanguageDifficulty::Everyday, ENPCLanguageDifficulty::Everyday,
			ENPCLanguageDifficulty::Educated, ENPCLanguageDifficulty::Educated, ENPCLanguageDifficulty::Expert });
		const float Disposition = Stream.FRandRange(25.f, 85.f);
		const bool bWanders = Stream.FRand() < 0.6f;
		const bool bGivesQuests = Stream.FRand() < 0.8f;

		const FName ActorName = MakeActorName(Person.Name);
		if (StaticFindObjectFast(nullptr, World->PersistentLevel, ActorName))
		{
			continue; // Already in the level (placed by hand, or spawned before).
		}

		FVector Point;
		if (!FindSpawnPoint(PlaceStream, Taken, Point))
		{
			UE_LOG(LogTemp, Warning, TEXT("[Roster] No spawn point found for %s."), Person.Name);
			continue;
		}
		Taken.Add(Point);

		const float HalfHeight = NPCClass->GetDefaultObject<ACharacter_NPC>()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FTransform Transform(FRotator(0.f, PlaceStream.FRandRange(0.f, 360.f), 0.f), Point + FVector(0.f, 0.f, HalfHeight + 5.f));

		FActorSpawnParameters Params;
		Params.Name = ActorName;
		Params.bDeferConstruction = true; // Fill in who they are before BeginPlay (which loads their save by this name).
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		ACharacter_NPC* NPC = World->SpawnActor<ACharacter_NPC>(NPCClass, Transform, Params);
		if (!NPC)
		{
			continue;
		}

		NPC->DisplayName = Person.Name;
		NPC->BaseName = Person.Name;
		if (const FRosterNames* Names = FindNames(Person.Name))
		{
			// The fun name for each language; BeginPlay picks the one for the language the NPC ends up speaking.
			for (int32 i = 0; i < 5; ++i)
			{
				if (Names->ByLanguage[i])
				{
					NPC->NamesByLanguage.Add(static_cast<ELearningLanguage>(i), Names->ByLanguage[i]);
				}
			}
		}
		NPC->Age = Person.Age;
		NPC->Gender = Person.Gender;
		NPC->Occupation = Person.Occupation;
		NPC->VerbalTics = Person.VerbalTics;
		NPC->Language = Person.Background;
		NPC->bAlwaysSpeakOwnLanguage = Person.Background == ELearningLanguage::English;
		NPC->Temperament = Temperament;
		NPC->Formality = Formality;
		NPC->LanguageDifficulty = Difficulty;
		NPC->Mood = NPC->RollMood(); // Not from Seed: mood is different each session and keeps changing.
		NPC->DispositionScore = Disposition;
		NPC->bCanGiveQuests = bGivesQuests;
		NPC->MovementMode = bWanders ? ENPCMovementMode::Wander : ENPCMovementMode::Stationed;

		NPC->FinishSpawning(Transform);
		++Spawned;
	}
	UE_LOG(LogTemp, Log, TEXT("[Roster] Spawned %d NPCs (seed %d, waited %.1f s for the navmesh)."), Spawned, Seed, WaitedForNavmesh);
}
