/*
 * Character_NPC implementation: AI/movement setup, disposition, conversation hooks,
 * wandering, and the legacy LLM prompt builder. See Character_NPC.h for an overview.
 */

#include "Character_NPC.h"
#include "CharacterAppearanceComponent.h"
#include "LangGameSettings.h"
#include "LangSaveSubsystem.h"
#include "LangSaveGame.h"
#include "QuestSubsystem.h"
#include "DialogueSubsystem.h"
#include "LearnerSubsystem.h"
#include "Engine/GameInstance.h"
#include "AIController.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "NPCNameplateWidget.h"
#include "NPCNameGenerator.h"
#include "EngineUtils.h"
#include "Components/CapsuleComponent.h"
#include "Components/WidgetComponent.h"


// Sets default values
ACharacter_NPC::ACharacter_NPC()
{
 	// Set this character to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;

	// Pathfinding (MoveToLocation) needs an AIController. "PlacedInWorldOrSpawned" means NPCs
	// dragged into the level *and* NPCs spawned at runtime both get one automatically.
	// Note: a Blueprint subclass or placed instance can override these in the Details panel (Pawn section).
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	// Face the direction of travel when wandering, rather than the controller's facing.
	// RotationRate is how fast (degrees/second) the NPC turns towards its movement direction.
	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.f, 360.f, 0.f);

	// Name + quest marker over the head. Screen space, so it always faces the camera and keeps its size.
	Nameplate = CreateDefaultSubobject<UWidgetComponent>(TEXT("Nameplate"));
	Nameplate->SetupAttachment(RootComponent);
	Nameplate->SetWidgetSpace(EWidgetSpace::Screen);
	Nameplate->SetWidgetClass(UNPCNameplateWidget::StaticClass());
	Nameplate->SetDrawAtDesiredSize(true);
	Nameplate->SetPivot(FVector2D(0.5f, 1.f)); // Bottom-centre sits on the anchor point.
	Nameplate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Nameplate->SetRelativeLocation(FVector(0.f, 0.f, 88.f + NameplateHeight));

	// Idle / Walk / emotes. NPCs start idling as soon as they stop (no IdleDelay).
	CharacterAnimation = CreateDefaultSubobject<UCharacterAnimComponent>(TEXT("CharacterAnimation"));
	CharacterAppearance = CreateDefaultSubobject<UCharacterAppearanceComponent>(TEXT("CharacterAppearance"));
}

void ACharacter_NPC::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// NPCs move around, so they must not be baked into the navmesh as obstacles.
	// Covers meshes added in Blueprint subclasses too (e.g. the placeholder sphere).
	// Without this, each NPC carves a hole in the navmesh exactly where it stands, so it
	// can never find a path out of that spot (this was the original "NPC won't wander" bug).
	// It's done here rather than in the constructor because Blueprint-added components
	// don't exist yet when the C++ constructor runs.
	TArray<UPrimitiveComponent*> Primitives;
	GetComponents<UPrimitiveComponent>(Primitives);
	for (UPrimitiveComponent* Primitive : Primitives)
	{
		Primitive->SetCanEverAffectNavigation(false);
	}
}

// Called when the game starts or when spawned
void ACharacter_NPC::BeginPlay()
{
	Super::BeginPlay();

	// NPCs speak whatever language the player picked in the menu, and switch when it changes.
	if (UGameInstance* GI = GetGameInstance())
	{
		if (ULearnerSubsystem* Learner = GI->GetSubsystem<ULearnerSubsystem>())
		{
			if (Learner->HasChosenLanguage() && !bAlwaysSpeakOwnLanguage)
			{
				Language = Learner->GetLearningLanguage();
			}
			Learner->OnLearningLanguageChosen.AddUniqueDynamic(this, &ACharacter_NPC::HandleLearningLanguageChosen);
		}
	}
	if (BaseName.IsEmpty())
	{
		BaseName = DisplayName;
	}
	ApplyLanguageName();

	// Modular look; body follows Gender. With bNewLookEachRun the seed gets a salt drawn once per game instance, so every
	// NPC looks different each time the game is started but stays the same for the whole run (any NPC respawned
	// mid-run, e.g. by a level reload, keeps its look). Off: seeded by BaseName alone, the same look every session.
	const bool bMale = Gender.TrimStartAndEnd().Equals(TEXT("Male"), ESearchCase::IgnoreCase);
	FString LookSeed = BaseName;
	if (bNewLookEachRun)
	{
		static TWeakObjectPtr<UGameInstance> SaltOwner;
		static int32 Salt = 0;
		if (SaltOwner.Get() != GetGameInstance())
		{
			SaltOwner = GetGameInstance();
			Salt = FMath::Rand();
		}
		LookSeed += FString::Printf(TEXT("#%d"), Salt);
	}
	if (!CharacterAppearance->ApplyAppearance(LookSeed, bMale))
	{
		CharacterAnimation->SetBody(bMale ? ECharacterBody::Man : ECharacterBody::Woman); // The old models.
	}

	// Restore how this NPC felt about the player last session (saved by ULangSaveSubsystem, keyed by NPC ID).
	// Without a saved value, the DispositionScore set in the editor is used.
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const ULangSaveSubsystem* Save = GI->GetSubsystem<ULangSaveSubsystem>())
		{
			if (const float* Saved = Save->GetData()->NpcDispositions.Find(GetNPCId()))
			{
				DispositionScore = *Saved;
			}
			// Restore conversation memory: recent lines, the long-term summary, and how many lines
			// still need summarizing (so an unsummarized conversation from last session isn't lost).
			if (const FNPCSavedMemory* Memory = Save->GetData()->NpcMemories.Find(GetNPCId()))
			{
				ConversationHistory = Memory->History;
				MemorySummary = Memory->Summary;
				UnsummarizedLines = Memory->UnsummarizedLines;
			}
		}
	}
	// Ensure the enum reflects the DispositionScore.
	RecalculateDispositionEnum();

	// Quests restored from a save refer to NPCs by ID; let the quest system link them to this actor.
	if (UQuestSubsystem* Quests = GetWorld()->GetSubsystem<UQuestSubsystem>())
	{
		Quests->RegisterNPC(this);
	}

	// The nameplate sits just above the capsule, whatever this NPC's size.
	if (Nameplate)
	{
		Nameplate->SetRelativeLocation(FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + NameplateHeight));
		Nameplate->InitWidget();
		if (UNPCNameplateWidget* Plate = Cast<UNPCNameplateWidget>(Nameplate->GetUserWidgetObject()))
		{
			Plate->SetNPC(this);
			TWeakObjectPtr<UNPCNameplateWidget> WeakPlate(Plate);
			GetWorldTimerManager().SetTimer(NameplateTimer, [WeakPlate]()
			{
				if (UNPCNameplateWidget* P = WeakPlate.Get()) P->Refresh();
			}, 0.25f, true, FMath::FRandRange(0.f, 0.25f));
		}
	}

	ScheduleMoodDrift();

	HomeLocation = GetActorLocation();
	GetCharacterMovement()->MaxWalkSpeed = WalkSpeed;
	if (MovementMode == ENPCMovementMode::Wander)
	{
		// A repeating 0.5s timer is plenty for "decide where to walk next" and cheaper than Tick.
		// The random first delay staggers NPCs so they don't all set off on the same frame.
		// Note: the mode is only checked here, so switching to Wander mid-game won't start wandering.
		GetWorldTimerManager().SetTimer(WanderTimer, this, &ACharacter_NPC::UpdateWander, 0.5f, true, FMath::FRandRange(0.f, 1.f));
	}
}

// Called every frame
void ACharacter_NPC::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

}

// Called to bind functionality to input
void ACharacter_NPC::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

}
// ---------------------------------------------------------------------------
// Mood
// ---------------------------------------------------------------------------

ENPCMood ACharacter_NPC::RollMood() const
{
	using M = ENPCMood;
	TArray<M> Pool;
	switch (Temperament)
	{
	case ENPCTemperament::Sanguine:    Pool = { M::Content, M::Content, M::Elated, M::Elated, M::Inspired, M::Neutral, M::Bored }; break;
	case ENPCTemperament::Melancholic: Pool = { M::Neutral, M::Neutral, M::Bored, M::Bored, M::Anxious, M::Content, M::Distressed }; break;
	case ENPCTemperament::Choleric:    Pool = { M::Neutral, M::Content, M::Angry, M::Angry, M::Inspired, M::Bored }; break;
	case ENPCTemperament::Phlegmatic:  Pool = { M::Neutral, M::Neutral, M::Content, M::Content, M::Bored }; break;
	case ENPCTemperament::Stoic:       Pool = { M::Neutral, M::Neutral, M::Neutral, M::Content, M::Content, M::Bored }; break;
	default: // Erratic: anything goes.
		Pool = { M::Distressed, M::Anxious, M::Neutral, M::Content, M::Elated, M::Angry, M::Fearful, M::Inspired, M::Bored }; break;
	}
	return Pool[FMath::RandRange(0, Pool.Num() - 1)];
}

void ACharacter_NPC::SetMood(ENPCMood NewMood)
{
	Mood = NewMood;
	ScheduleMoodDrift(); // Restart the clock so the new mood lasts a while.
}

void ACharacter_NPC::ScheduleMoodDrift()
{
	UWorld* World = GetWorld();
	if (!World || !bMoodChanges)
	{
		return;
	}
	const float Min = FMath::Max(5.f, FMath::Min(MoodChangeInterval.X, MoodChangeInterval.Y));
	const float Max = FMath::Max(Min, FMath::Max(MoodChangeInterval.X, MoodChangeInterval.Y));
	World->GetTimerManager().SetTimer(MoodTimer, this, &ACharacter_NPC::DriftMood, FMath::FRandRange(Min, Max), false);
}

void ACharacter_NPC::DriftMood()
{
	if (bInConversation)
	{
		// Don't switch mid-chat; try again shortly after.
		GetWorldTimerManager().SetTimer(MoodTimer, this, &ACharacter_NPC::DriftMood, 20.f, false);
		return;
	}
	Mood = RollMood();
	ScheduleMoodDrift();
}

void ACharacter_NPC::ModifyDisposition(float Delta) {
	//Called to update the NPC's disposition towards the player when they complete or fail a task.
	DispositionScore = FMath::Clamp(DispositionScore + Delta, -100.f, 100.f);
	RecalculateDispositionEnum();
}
void ACharacter_NPC::RecalculateDispositionEnum() {
	//Update the Disposition enum to reflect the new DispositionScore.
	if (DispositionScore <= -60.f) Disposition = ENPCDisposition::Hostile;
	else if (DispositionScore <= -20.f) Disposition = ENPCDisposition::Suspicious;
	else if (DispositionScore <= 20.f) Disposition = ENPCDisposition::Indifferent;
	else if (DispositionScore <= 60.f) Disposition = ENPCDisposition::Friendly;
	else Disposition = ENPCDisposition::Devoted;
}
// ---------------------------------------------------------------------------
// Quests & conversation
// ---------------------------------------------------------------------------

bool ACharacter_NPC::SpeaksSameLanguageAs(const ACharacter_NPC* Other) const {
	return Other && Language == Other->Language;
}

bool ACharacter_NPC::WillShareInformation() const {
	// Deliberately decided in code, not by the LLM: if the model chose whether to share,
	// a hostile or cryptic persona could refuse forever and leave the player stuck on a quest.
	return DispositionScore > ULangGameSettings::Get()->MinDispositionScoreToShare;
}

void ACharacter_NPC::AddToHistory(bool bFromPlayer, const FString& Text) {
	// Rolling window: append the new turn, then drop the oldest ones beyond MaxHistoryTurns.
	if (Text.IsEmpty()) return;
	FDialogueTurn& Turn = ConversationHistory.AddDefaulted_GetRef();
	Turn.bFromPlayer = bFromPlayer;
	Turn.Text = Text;
	if (ConversationHistory.Num() > MaxHistoryTurns) {
		ConversationHistory.RemoveAt(0, ConversationHistory.Num() - MaxHistoryTurns);
	}
	++UnsummarizedLines;

	// History is saved between sessions, so schedule a save (batched with anything else this frame).
	if (const UGameInstance* GI = GetGameInstance()) {
		if (ULangSaveSubsystem* Save = GI->GetSubsystem<ULangSaveSubsystem>()) {
			Save->MarkDirty();
		}
	}
}

void ACharacter_NPC::BeginConversation(AActor* With) {
	bInConversation = true;
	if (AAIController* AI = Cast<AAIController>(GetController())) {
		AI->StopMovement();
	}
	if (With) {
		// Yaw only, so the NPC turns to face the player without tilting up or down.
		const FVector ToOther = With->GetActorLocation() - GetActorLocation();
		SetActorRotation(FRotator(0.f, ToOther.Rotation().Yaw, 0.f));
	}
	if (CharacterAnimation)
	{
		CharacterAnimation->PlayEmote(ECharacterEmote::Wave); // Hello! (The player waves too; see ALangGameHUD::OpenDialogue.)
	}
}

void ACharacter_NPC::EndConversation() {
	bInConversation = false;
	NextWanderTime = -1.0; //Pause a moment before walking off again.

	//Fold what was just said into the NPC's long-term memory summary.
	if (UDialogueSubsystem* Dialogue = GetWorld()->GetSubsystem<UDialogueSubsystem>()) {
		Dialogue->UpdateMemorySummary(this, true);
	}
}

// ---------------------------------------------------------------------------
// Animation & emotes
// ---------------------------------------------------------------------------

void ACharacter_NPC::ReactToLine(ENPCDialogueBeat Beat, ECharacterEmote Suggested)
{
	if (bEmoteOnLines && CharacterAnimation)
	{
		ECharacterEmote Emote = ChooseEmote(Beat, Suggested);
		// Already waved hello when the conversation opened (BeginConversation): don't wave again.
		if (Emote == ECharacterEmote::Wave)
		{
			Emote = ECharacterEmote::Nod;
		}
		CharacterAnimation->QueueEmote(Emote);
	}
}

/*
 * Default emote choice. The API's suggestion wins when there is one, since it has read the actual
 * line. Otherwise:
 *   1. the beat gives a few fitting options, depending on how the NPC feels about the player;
 *   2. the temperament restyles them (a stoic nods where a sanguine NPC would laugh);
 *   3. a strong current mood overrides (an angry NPC fumes at bad news);
 *   4. one is picked at random, avoiding the emote played last time so replies don't look canned.
 */
ECharacterEmote ACharacter_NPC::ChooseEmote_Implementation(ENPCDialogueBeat Beat, ECharacterEmote Suggested)
{
	if (Suggested != ECharacterEmote::None) return Suggested;

	using E = ECharacterEmote;
	using B = ENPCDialogueBeat;
	const bool bHostile = Disposition == ENPCDisposition::Hostile;
	const bool bCold = bHostile || Disposition == ENPCDisposition::Suspicious;
	const bool bWarm = Disposition == ENPCDisposition::Friendly || Disposition == ENPCDisposition::Devoted;
	const bool bDevoted = Disposition == ENPCDisposition::Devoted;

	// 1. Beat (and disposition). Tone = is this good news, bad news or neither, for steps 2-3.
	enum class ETone { Good, Neutral, Bad };
	ETone Tone = ETone::Neutral;
	TArray<E> Options;
	switch (Beat)
	{
	case B::Greeting:
		Options = bHostile ? TArray<E>{ E::Angry, E::HeadShake }
			: bCold ? TArray<E>{ E::Thinking, E::Shrug }
			: bDevoted ? TArray<E>{ E::Wave, E::Overjoyed, E::Loving }
			: TArray<E>{ E::Wave };
		Tone = bCold ? ETone::Bad : ETone::Good;
		break;
	case B::SmallTalk:
		Options = bHostile ? TArray<E>{ E::Angry, E::HeadShake, E::Shrug }
			: bCold ? TArray<E>{ E::Thinking, E::Shrug, E::HeadShake }
			: bDevoted ? TArray<E>{ E::Laugh, E::Loving, E::Nod, E::Overjoyed }
			: bWarm ? TArray<E>{ E::Nod, E::Laugh, E::Thinking }
			: TArray<E>{ E::Nod, E::Shrug, E::Thinking };
		break;
	case B::OfferQuest:
	case B::AwaitReport:
	case B::ShareAnswer:
		Options = { E::Thinking, E::Nod };
		break;
	case B::QuestReminder:
	case B::WrongQuestion:
		Options = { E::Shrug, E::HeadShake, E::Thinking };
		break;
	case B::WithholdAnswer:
		Options = bHostile ? TArray<E>{ E::Angry, E::HeadShake } : TArray<E>{ E::HeadShake, E::Shrug };
		Tone = ETone::Bad;
		break;
	case B::ReportAccepted:
		Options = bDevoted ? TArray<E>{ E::Overjoyed, E::Loving, E::Clap } : TArray<E>{ E::Overjoyed, E::Clap };
		Tone = ETone::Good;
		break;
	case B::ReportPartial:
		Options = { E::Thinking, E::Shrug, E::Nod };
		break;
	case B::ReportRejected:
		Options = { E::Sad, E::HeadShake };
		Tone = ETone::Bad;
		break;
	case B::CorrectMistake:
		Options = { E::Thinking, E::HeadShake, E::Shrug };
		Tone = ETone::Bad;
		break;
	default:
		Options = { E::Nod };
		break;
	}

	// 2. Temperament.
	for (E& Option : Options)
	{
		switch (Temperament)
		{
		case ENPCTemperament::Stoic: // Restrained: small gestures only.
			if (Option == E::Overjoyed || Option == E::Laugh || Option == E::Clap || Option == E::Loving) Option = E::Nod;
			else if (Option == E::Shocked || Option == E::Scared) Option = E::Thinking;
			else if (Option == E::Angry) Option = E::HeadShake;
			break;
		case ENPCTemperament::Phlegmatic: // Unflappable.
			if (Option == E::Angry || Option == E::Shocked || Option == E::Scared) Option = E::Shrug;
			else if (Option == E::Overjoyed) Option = E::Clap;
			break;
		case ENPCTemperament::Melancholic: // Muted joy.
			if (Option == E::Overjoyed) Option = E::Clap;
			else if (Option == E::Laugh) Option = E::Nod;
			break;
		default:
			break;
		}
	}
	switch (Temperament)
	{
	case ENPCTemperament::Melancholic:
		if (Tone == ETone::Bad) Options.Add(E::Sad);
		break;
	case ENPCTemperament::Sanguine:
		if (Tone != ETone::Bad) Options.Add(E::Laugh);
		if (Tone == ETone::Good) Options.Add(E::Overjoyed);
		break;
	case ENPCTemperament::Choleric:
		if (Tone == ETone::Bad) Options = { E::Angry };
		else if (Beat == B::QuestReminder) Options.Add(E::Angry); // Impatient.
		break;
	default:
		break;
	}

	// 3. Mood (the NPC's current state beats its usual temperament).
	switch (Mood)
	{
	case ENPCMood::Angry:      if (Tone != ETone::Good) Options = { E::Angry }; break;
	case ENPCMood::Fearful:    if (Tone != ETone::Good) Options = { E::Scared }; break;
	case ENPCMood::Anxious:    if (Tone == ETone::Bad) Options = { E::Scared, E::Shrug }; else Options.Add(E::Scared); break;
	case ENPCMood::Distressed: if (Tone != ETone::Good) Options = { E::Sad }; break;
	case ENPCMood::Elated:     if (Tone != ETone::Bad) { Options.Add(E::Overjoyed); Options.Add(E::Laugh); } break;
	case ENPCMood::Inspired:   if (Tone != ETone::Bad) { Options.Add(E::Thinking); Options.Add(E::Overjoyed); } break;
	case ENPCMood::Bored:      if (Tone == ETone::Neutral) Options = { E::Shrug, E::Nod }; break;
	default: break;
	}

	// Erratic NPCs sometimes react with something unexpected.
	if (Temperament == ENPCTemperament::Erratic && FMath::FRand() < 0.3f)
	{
		Options = { E::Shocked, E::Laugh, E::Scared, E::Overjoyed, E::Angry, E::Thinking };
	}

	// 4. Pick, avoiding a repeat when there's a choice.
	if (Options.Num() > 1)
	{
		Options.Remove(CharacterAnimation ? CharacterAnimation->GetLastEmote() : ECharacterEmote::None);
	}
	return Options.Num() > 0 ? Options[FMath::RandRange(0, Options.Num() - 1)] : E::None;
}

FString ACharacter_NPC::EmoteToApiName(ECharacterEmote Emote)
{
	// "HeadShake" -> "head_shake"
	const FString Name = StaticEnum<ECharacterEmote>()->GetNameStringByValue(static_cast<int64>(Emote));
	FString Out;
	for (int32 i = 0; i < Name.Len(); ++i)
	{
		if (i > 0 && FChar::IsUpper(Name[i])) Out.AppendChar(TEXT('_'));
		Out.AppendChar(FChar::ToLower(Name[i]));
	}
	return Out;
}

ECharacterEmote ACharacter_NPC::EmoteFromApiName(const FString& Name)
{
	FString Key = Name.TrimStartAndEnd().ToLower();
	Key.ReplaceInline(TEXT("_"), TEXT(""));
	Key.ReplaceInline(TEXT("-"), TEXT(""));
	Key.ReplaceInline(TEXT(" "), TEXT(""));
	if (Key.IsEmpty()) return ECharacterEmote::None;

	const UEnum* EmoteEnum = StaticEnum<ECharacterEmote>();
	for (int32 i = 0; i < EmoteEnum->NumEnums() - 1; ++i)
	{
		if (EmoteEnum->GetNameStringByIndex(i).ToLower() == Key)
		{
			return static_cast<ECharacterEmote>(EmoteEnum->GetValueByIndex(i));
		}
	}
	// Words an LLM is likely to use instead of the listed names.
	static const TMap<FString, ECharacterEmote> Synonyms = {
		{ TEXT("happy"), ECharacterEmote::Overjoyed }, { TEXT("joy"), ECharacterEmote::Overjoyed }, { TEXT("joyful"), ECharacterEmote::Overjoyed },
		{ TEXT("excited"), ECharacterEmote::Overjoyed }, { TEXT("delighted"), ECharacterEmote::Overjoyed },
		{ TEXT("amused"), ECharacterEmote::Laugh }, { TEXT("laughing"), ECharacterEmote::Laugh },
		{ TEXT("proud"), ECharacterEmote::Clap }, { TEXT("impressed"), ECharacterEmote::Clap },
		{ TEXT("love"), ECharacterEmote::Loving }, { TEXT("affectionate"), ECharacterEmote::Loving }, { TEXT("grateful"), ECharacterEmote::Loving },
		{ TEXT("annoyed"), ECharacterEmote::Angry }, { TEXT("furious"), ECharacterEmote::Angry }, { TEXT("frustrated"), ECharacterEmote::Angry },
		{ TEXT("curious"), ECharacterEmote::Thinking }, { TEXT("pondering"), ECharacterEmote::Thinking }, { TEXT("think"), ECharacterEmote::Thinking },
		{ TEXT("surprised"), ECharacterEmote::Shocked }, { TEXT("surprise"), ECharacterEmote::Shocked }, { TEXT("astonished"), ECharacterEmote::Shocked },
		{ TEXT("afraid"), ECharacterEmote::Scared }, { TEXT("fear"), ECharacterEmote::Scared }, { TEXT("fearful"), ECharacterEmote::Scared }, { TEXT("nervous"), ECharacterEmote::Scared },
		{ TEXT("unhappy"), ECharacterEmote::Sad }, { TEXT("disappointed"), ECharacterEmote::Sad }, { TEXT("sorrow"), ECharacterEmote::Sad },
		{ TEXT("yes"), ECharacterEmote::Nod }, { TEXT("agree"), ECharacterEmote::Nod }, { TEXT("neutral"), ECharacterEmote::Nod },
		{ TEXT("no"), ECharacterEmote::HeadShake }, { TEXT("disagree"), ECharacterEmote::HeadShake },
		{ TEXT("confused"), ECharacterEmote::Shrug }, { TEXT("unsure"), ECharacterEmote::Shrug }, { TEXT("indifferent"), ECharacterEmote::Shrug },
		{ TEXT("greeting"), ECharacterEmote::Wave }, { TEXT("hello"), ECharacterEmote::Wave }, { TEXT("goodbye"), ECharacterEmote::Wave },
	};
	const ECharacterEmote* Found = Synonyms.Find(Key);
	return Found ? *Found : ECharacterEmote::None;
}

/*
 * Wander loop, driven by the 0.5s timer started in BeginPlay. Each call is one step of a small state machine:
 *
 *   walking  --(arrives, move status becomes Idle)-->  choose a random pause (NextWanderTime)
 *   pausing  --(NextWanderTime reached)------------->  pick a random navmesh point near HomeLocation, walk there
 *
 * Talking to the player freezes the loop (bInConversation), and EndConversation resets the pause so the
 * NPC waits a moment before walking off.
 */
void ACharacter_NPC::UpdateWander() {
	if (MovementMode != ENPCMovementMode::Wander || bInConversation) return;

	AAIController* AI = Cast<AAIController>(GetController());
	if (AI && AI->GetMoveStatus() != EPathFollowingStatus::Idle) return; //Still walking.

	//Arrived (or never left): wait a random pause before the next walk.
	const double Now = GetWorld()->GetTimeSeconds();
	if (NextWanderTime < 0.0) {
		NextWanderTime = Now + FMath::FRandRange(WanderPauseMin, FMath::Max(WanderPauseMin, WanderPauseMax));
		return;
	}
	if (Now < NextWanderTime) return;
	NextWanderTime = -1.0;

	//Each failure below is logged once per wander attempt (every few seconds).
	if (!AI) {
		AController* Current = GetController();
		UE_LOG(LogTemp, Warning, TEXT("[Wander] %s can't wander: not possessed by an AIController (controller: %s). Check 'Auto Possess AI' and 'AI Controller Class' on the NPC."),
			*DisplayName, Current ? *Current->GetClass()->GetName() : TEXT("none"));
		return;
	}

	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!Nav) {
		UE_LOG(LogTemp, Warning, TEXT("[Wander] %s can't wander: the world has no navigation system."), *DisplayName);
		return;
	}

	//Snap the home point onto the navmesh first, in case the NPC stands slightly off it.
	//The extent is the search box (half-size, in cm) around HomeLocation; tall in Z to cope with
	//the NPC's origin being at capsule centre height, well above the navmesh surface.
	FNavLocation Origin;
	const FVector Origin3D = Nav->ProjectPointToNavigation(HomeLocation, Origin, FVector(300.f, 300.f, 500.f))
		? Origin.Location
		: HomeLocation;

	FNavLocation Destination;
	if (!Nav->GetRandomReachablePointInRadius(Origin3D, WanderRadius, Destination)) {
		UE_LOG(LogTemp, Warning, TEXT("[Wander] %s can't wander: no navmesh within %.0f units of %s. Add a NavMeshBoundsVolume covering the NPC (press P in the viewport to see the navmesh)."),
			*DisplayName, WanderRadius, *HomeLocation.ToCompactString());
		return;
	}

	//50 = acceptance radius in cm: close enough counts as arrived. Once the move finishes the
	//controller's move status returns to Idle, which the next UpdateWander call picks up.
	const EPathFollowingRequestResult::Type Result = AI->MoveToLocation(Destination.Location, 50.f);
	if (Result == EPathFollowingRequestResult::Failed) {
		UE_LOG(LogTemp, Warning, TEXT("[Wander] %s: MoveToLocation to %s failed."), *DisplayName, *Destination.Location.ToCompactString());
	}
}

// Used for the scripted (mock/offline) lines, e.g. "Go and ask {Target} about {Topic}" ->
// "Go and ask Teighnuh about la manzana". Unknown placeholders are left as-is by FString::Format.
FString ACharacter_NPC::FormatQuestLine(const FString& Template, const FNPCQuest& Quest) {
	FStringFormatNamedArguments Args;
	// Names stored on the quest, so this works even before a restored quest's NPC pointers are filled in.
	Args.Add(TEXT("Giver"), Quest.GiverName);
	Args.Add(TEXT("Target"), Quest.TargetName);
	Args.Add(TEXT("Topic"), Quest.Topic.Topic);
	return FString::Format(*Template, Args);
}

// ---------------------------------------------------------------------------
// Legacy: persona prompt for the old in-process llama.cpp model.
// The API now receives this NPC's fields as JSON (ULangApiSubsystem::NpcToJson) and builds its own
// prompt, but the wording below is a useful reference for whoever writes the API's prompts.
// bIncludeMemory / bIncludeRelations are placeholders and currently have no effect.
// ---------------------------------------------------------------------------
FString ACharacter_NPC::BuildLLMSystemPrompt(bool bIncludeMemory, bool bIncludeRelations) const {
	FString Out;
	Out.Reserve(4048);
	Out += TEXT("You are roleplaying as a non-playable character (NPC) in a game designed to help players learn foreign languages. ");
	Out += TEXT("Use all of the following attributes to produce a response that feels authentic to this character.\n");

	//Identity
	Out += TEXT("Identity:\n");
	Out += FString::Printf(TEXT("Name: %s\n"), 
		*DisplayName);
	Out += FString::Printf(TEXT("Age: %d\n"), 
		Age);
	Out += FString::Printf(TEXT("Gender: %s\n"), 
		*Gender);
	Out += FString::Printf(TEXT("Occupation: %s\n"), 
		*Occupation);
	Out += FString::Printf(TEXT("Respond ONLY in Spoken Language: %s\n"), 
		*ULanguageLibrary::GetLanguageName(Language));
	//Personality
	Out += TEXT("Personality:\n");
	Out += FString::Printf(TEXT("Unchanging Temperament: %s\n"), 
		*TemperamentToString(Temperament));
	Out += FString::Printf(TEXT("Current Mood: %s\n"), 
		*MoodToString(Mood));
	//Speech Style
	Out += TEXT("Speech Style:\n");
	Out += FString::Printf(TEXT("Formality: %s\n"), 
		*FormalityToString(Formality));
	Out += FString::Printf(TEXT("Language Level: %s\n"), 
		*LanguageDifficultyToString(LanguageDifficulty));
	if (!VerbalTics.IsEmpty()) {
		Out += FString::Printf(TEXT("Verbal Habits: %s\n"), 
			*VerbalTics);
	}
	//Disposition
	Out += TEXT("Disposition toward the player:\n");
	Out += TEXT("Let this disposition color your tone, willingness to help, and how much you volunteer or withhold.\n");
	Out += FString::Printf(TEXT("Current Disposition: %s (score %d/100)\n"), 
		*DispositionToString(Disposition), 
		FMath::RoundToInt(DispositionScore));
	Out += TEXT("STRICT Instructions:\n");
	Out += TEXT("Stay completely in character at all times. Never break the fourth wall or acknowledge being an AI. ");
	Out += TEXT("Never use profanity, religious language, or racist terminology or stereotypes. ");
	Out += TEXT("Do not list or narrate these attributes, embody them naturally. Speak only in your Spoken Language. Respond in fewer than 4 sentences.");

	UE_LOG(LogTemp, Warning, TEXT("%s"), *Out);
	return Out;
}
//Private Helpers
FString ACharacter_NPC::FormalityToString(ENPCFormality Value) {
	switch (Value) {
		case ENPCFormality::Crude: return TEXT("crude and street-level; use occasional slang, contractions");
		case ENPCFormality::Casual: return TEXT("casual and relaxed; contractions are fine, informal phrasing");
		case ENPCFormality::Neutral: return TEXT("neutral; mix of casual and formal depending on context");
		case ENPCFormality::Formal: return TEXT("formal; polite address, full sentences, avoid contractions");
		case ENPCFormality::Scholarly: return TEXT("scholarly; elevated diction, classical turns of phrase, verbose");
		default: return TEXT("neutral");
	}
}
FString ACharacter_NPC::LanguageDifficultyToString(ENPCLanguageDifficulty Value) {
	switch (Value) {
		case ENPCLanguageDifficulty::Simple: return TEXT("simple; short words, short sentences, no jargon; speaks like a child or uneducated adult");
		case ENPCLanguageDifficulty::Everyday: return TEXT("everyday; common vocabulary, clear sentences");
		case ENPCLanguageDifficulty::Educated: return TEXT("educated; varied vocabulary, subordinate clauses, occasional uncommon words");
		case ENPCLanguageDifficulty::Expert: return TEXT("expert; uses domain-specific jargon freely; assumes listener can keep up");
		case ENPCLanguageDifficulty::Cryptic: return TEXT("cryptic; speaks in riddles, metaphors, allusions; rarely gives a straight answer but always uses correct grammar and advanced vocabulary");
		default: return TEXT("everyday");
	}
}
FString ACharacter_NPC::DispositionToString(ENPCDisposition Value) {
	switch (Value) {
		case ENPCDisposition::Hostile: return TEXT("hostile; actively antagonistic, may threaten or insult");
		case ENPCDisposition::Suspicious: return TEXT("suspicious; guarded, questions motives, withholds personal information");
		case ENPCDisposition::Indifferent: return TEXT("indifferent; neutral, transactional, no warmth or hostility");
		case ENPCDisposition::Friendly: return TEXT("friendly; helpful, warm, willing to share personal or useful information");
		case ENPCDisposition::Devoted: return TEXT("devoted; deeply loyal, eager to help, may share secrets");
		default: return TEXT("indifferent");
	}
}
FString ACharacter_NPC::TemperamentToString(ENPCTemperament Value) {
	switch (Value) {
		case ENPCTemperament::Melancholic: return TEXT("melancholic; introspective, prone to pessimism, ruminates");
		case ENPCTemperament::Phlegmatic: return TEXT("phlegmatic; calm, slow to react, rarely excited or upset");
		case ENPCTemperament::Sanguine: return TEXT("sanguine; cheerful, sociable optimistic, easily distracted");
		case ENPCTemperament::Choleric: return TEXT("choleric; hot-headed, decisive, quick to anger or enthusiasm");
		case ENPCTemperament::Stoic: return TEXT("stoic; emotionally restrained, matter-of-fact, endures hardship silently");
		case ENPCTemperament::Erratic: return TEXT("erratic; unpredictable mood swings, hard to read, unstable");
		default: return TEXT("calm");
	}
}
FString ACharacter_NPC::MoodToString(ENPCMood Value) {
	switch (Value) {
	case ENPCMood::Distressed: return TEXT("distressed; clearly suffering or overwhelmed");
	case ENPCMood::Anxious: return TEXT("anxious; nervous, on edge, easily startled");
	case ENPCMood::Neutral: return TEXT("neutral; neither happy nor sad");
	case ENPCMood::Content: return TEXT("content; at ease, in a good place");
	case ENPCMood::Elated: return TEXT("elated; very happy or excited");
	case ENPCMood::Angry: return TEXT("angry; irritable, short-tempered right now");
	case ENPCMood::Fearful: return TEXT("fearful; afraid of something specific or general");
	case ENPCMood::Inspired: return TEXT("inspired; intensely motivated, feeling creative, excited about possibilities");
	case ENPCMood::Bored: return TEXT("bored; lack of interest, stimulation and engagement. restless, lethargic");
	default: return TEXT("neutral");
	}
}
void ACharacter_NPC::HandleLearningLanguageChosen(ELearningLanguage NewLanguage)
{
	if (bAlwaysSpeakOwnLanguage)
	{
		return;
	}
	Language = NewLanguage;
	ApplyLanguageName();
}

TArray<FString> ACharacter_NPC::GetNameParts() const
{
	auto Fold = [](const FString& In)
	{
		static const TMap<TCHAR, TCHAR> Plain = {
			{ TEXT('á'), TEXT('a') }, { TEXT('é'), TEXT('e') }, { TEXT('í'), TEXT('i') }, { TEXT('ó'), TEXT('o') }, { TEXT('ú'), TEXT('u') },
			{ TEXT('à'), TEXT('a') }, { TEXT('è'), TEXT('e') }, { TEXT('ñ'), TEXT('n') }, { TEXT('ü'), TEXT('u') }, { TEXT('ö'), TEXT('o') },
			{ TEXT('ä'), TEXT('a') }, { TEXT('ç'), TEXT('c') },
		};
		FString Out = In.ToLower();
		for (TCHAR& C : Out)
		{
			if (const TCHAR* Mapped = Plain.Find(C)) C = *Mapped;
		}
		return Out;
	};

	TArray<FString> Base, Shown, Out;
	if (!GeneratedFirstName.IsEmpty())
	{
		// A generated name: only the first name is a name ("Mór" in "Seán Mór", "Jolly" in "Jolly Josh" are ordinary words).
		Out.Add(GeneratedFirstName);
		return Out;
	}
	(BaseName.IsEmpty() ? DisplayName : BaseName).ParseIntoArrayWS(Base);
	DisplayName.ParseIntoArrayWS(Shown);
	TSet<FString> BaseFolded;
	for (const FString& Word : Base)
	{
		Out.AddUnique(Word);
		BaseFolded.Add(Fold(Word));
	}
	for (const FString& Word : Shown)
	{
		if (BaseFolded.Contains(Fold(Word)))
		{
			Out.AddUnique(Word);
		}
	}
	return Out;
}

void ACharacter_NPC::ApplyLanguageName()
{
	GeneratedFirstName.Reset();
	if (bGenerateName)
	{
		const bool bMale = Gender.TrimStartAndEnd().Equals(TEXT("Male"), ESearchCase::IgnoreCase);
		const uint32 Seed = HashCombine(GetTypeHash(GetFName().ToString()), static_cast<uint32>(Language));
		// Another name if someone already has this one (the order NPCs start in only matters on a clash).
		for (int32 Attempt = 0; Attempt < 20; ++Attempt)
		{
			const FGeneratedNPCName Name = NPCNameGenerator::Make(Language, bMale, Seed, Attempt);
			if (Name.Full.IsEmpty())
			{
				break; // No generator for this language.
			}
			bool bTaken = false;
			if (UWorld* World = GetWorld())
			{
				for (TActorIterator<ACharacter_NPC> It(World); It; ++It)
				{
					if (*It != this && It->DisplayName.Equals(Name.Full, ESearchCase::IgnoreCase))
					{
						bTaken = true;
						break;
					}
				}
			}
			if (!bTaken || Attempt == 19)
			{
				DisplayName = Name.Full;
				GeneratedFirstName = Name.FirstName;
				return;
			}
		}
	}
	const FString* Named = NamesByLanguage.Find(Language);
	if (Named && !Named->IsEmpty())
	{
		DisplayName = *Named;
	}
	else if (!BaseName.IsEmpty())
	{
		DisplayName = BaseName;
	}
}
