/*
 * Character_NPC
 *
 * A non-player character the player can walk up to and talk to (interact key, E).
 *
 * The NPC itself is mostly *data*: who it is, how it speaks, how it feels about the player,
 * what it knows, and how it moves. The conversation logic lives elsewhere:
 *   - UDialogueSubsystem runs each conversation turn (check input -> decide -> get reply).
 *   - UQuestSubsystem stores and changes quest state.
 *   - ULangApiSubsystem sends this NPC's data to the API, which writes its lines in character.
 *
 * Everything in the "NPC|..." categories is editable per instance in the level, so each placed
 * NPC can have its own personality, language and knowledge.
 */
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Engine/TimerHandle.h"
#include "NPCQuestTypes.h"
#include "LanguageTypes.h"
#include "LangApiTypes.h"
#include "CharacterAnimComponent.h"
#include "Character_NPC.generated.h"

class UWidgetComponent;

/** Basic wandering behavior */
UENUM(BlueprintType)
enum class ENPCMovementMode : uint8 {
	Stationed UMETA(DisplayName = "Stationed"), // Stands where it was placed.
	Wander UMETA(DisplayName = "Wander"),       // Walks to random navmesh points around its start location.
};

/*
* How formally the NPC speaks. Informs vocabulary and sentence structure expectations of LLM responses.
*/
UENUM(BlueprintType)
enum class ENPCFormality : uint8 {
	Crude UMETA(DisplayName="Crude"),
	Casual UMETA(DisplayName = "Casual"),
	Neutral UMETA(DisplayName = "Neutral"),
	Formal UMETA(DisplayName = "Formal"),
	Scholarly UMETA(DisplayName = "Scholarly"),
};
/*
* The language difficulty used by the NPC. Vocabulary and syntatic complexity that the NPC's responses should use.
* This is the main lever for matching an NPC to the player's level: beginners should meet Simple/Everyday NPCs first.
*/
UENUM(BlueprintType)
enum class ENPCLanguageDifficulty : uint8 {
	Simple UMETA(DisplayName = "Simple (child-like, short sentences)"),
	Everyday UMETA(DisplayName = "Everyday (common words)"),
	Educated UMETA(DisplayName = "Educated (varied vocabulary)"),
	Expert UMETA(DisplayName = "Expert (advanced vocabulary)"),
	Cryptic UMETA(DisplayName = "Cryptic (riddles, metaphor-heavy)"),
};
/* General, unchanging temperament of the NPC. These can be expanded to create many different personalities. */
UENUM(BlueprintType)
enum class ENPCTemperament : uint8 {
	Melancholic UMETA(DisplayName = "Melancholic"), //Gloomy, analytical
	Phlegmatic UMETA(DisplayName = "Phlegmatic"), //Calm, easy-going
	Sanguine UMETA(DisplayName = "Sanguine"), //Extroverted, optimistic
	Choleric UMETA(DisplayName = "Choleric"), //Assertive, quick-tempered, decisive
	Stoic UMETA(DisplayName = "Stoic"), //Calm, independent, purposeful, concise
	Erratic UMETA(DisplayName = "Erratic"), //Inconsistent, unpredictable, unstable
};
/*
* The NPC's current emotional disposition toward the player.
* Derived from DispositionScore (see RecalculateDispositionEnum) — edit the score, not this, to change it.
*/
UENUM(BlueprintType)
enum class ENPCDisposition : uint8 {
	Hostile UMETA(DisplayName = "Hostile"),         // score <= -60
	Suspicious UMETA(DisplayName = "Suspicious"),   // score <= -20
	Indifferent UMETA(DisplayName = "Indifferent"), // score <=  20
	Friendly UMETA(DisplayName = "Friendly"),       // score <=  60
	Devoted UMETA(DisplayName = "Devoted"),         // score  >  60
};
/* The NPC's current mood, changes during gameplay. */
UENUM(BlueprintType)
enum class ENPCMood : uint8 {
	Distressed UMETA(DisplayName = "Distressed"),
	Anxious UMETA(DisplayName = "Anxious"),
	Neutral UMETA(DisplayName = "Neutral"),
	Content UMETA(DisplayName = "Content"),
	Elated UMETA(DisplayName = "Elated"),
	Angry UMETA(DisplayName = "Angry"),
	Fearful UMETA(DisplayName = "Fearful"),
	Inspired UMETA(DisplayName = "Inspired"),
	Bored UMETA(DisplayName = "Bored"),
};

UCLASS()
class LANGGAME_API ACharacter_NPC : public ACharacter
{
	GENERATED_BODY()

public:
	/** Sets up AI possession and movement defaults (see .cpp). */
	ACharacter_NPC();

protected:
	/**
	 * Runs in the editor whenever the NPC is placed, moved or edited, and again when spawned.
	 * Stops the NPC's own meshes from cutting holes in the navmesh.
	 */
	virtual void OnConstruction(const FTransform& Transform) override;

	/** Syncs the disposition enum, remembers the start location and starts the wander timer. */
	virtual void BeginPlay() override;

	/** Makes this NPC speak the language the player picked in the menu. */
	UFUNCTION()
	void HandleLearningLanguageChosen(ELearningLanguage NewLanguage);

public:
	/** Name and quest marker over the NPC's head (UNPCNameplateWidget, screen space). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NPC|UI")
	TObjectPtr<UWidgetComponent> Nameplate;

	/** How far above the top of the capsule the nameplate floats (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|UI")
	float NameplateHeight = 35.f;

	// Called every frame (currently unused — wandering runs on a timer instead).
	virtual void Tick(float DeltaTime) override;

	// Called to bind functionality to input (unused: NPCs are AI-controlled).
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	// ── Identity ─────────────────────────────────────────────────────────────
	// Sent to the API so the NPC can talk about itself consistently.

	/** Name shown in the dialogue panel and used in quest text ("Go and ask {Target}..."). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Identity")
	FString DisplayName = TEXT("Unknown");

	/**
	 * The name this NPC goes by in each language, e.g. German "Lukas der Pünktliche", Irish "Lukas an Chloig".
	 * When the NPC's language changes, DisplayName becomes the entry for it (or BaseName if there's none), so the
	 * name fits the language the NPC is speaking and the model / translator leaves it alone.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Identity")
	TMap<ELearningLanguage, FString> NamesByLanguage;

	/** The name used for languages missing from NamesByLanguage. Taken from DisplayName at BeginPlay if empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Identity")
	FString BaseName;

	/**
	 * Make the name from Gender and the language the NPC speaks (English "Jolly Josh", Irish "Seán Mór" / "Máire Mhór":
	 * NPCNameGenerator) instead of NamesByLanguage / BaseName, so the name always matches the gender. Stable per NPC
	 * (seeded by the actor's name), so saved quests keep finding the same names. Languages without a generator, or
	 * this off, use NamesByLanguage / BaseName as before.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Identity")
	bool bGenerateName = true;

	/** The first name inside a generated DisplayName ("Seán" in "Seán Mór"); empty when the name isn't generated. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "NPC|Identity")
	FString GeneratedFirstName;

	/** Sets DisplayName for the current Language: generated (bGenerateName), else from NamesByLanguage, else BaseName. */
	void ApplyLanguageName();

	/**
	 * The words of this NPC's name that are a real name rather than a title: BaseName's words, plus the words of
	 * DisplayName that match one of them ignoring accents ("Félix" for "Felix"). For "Lukas der Pünktliche" that's
	 * "Lukas" (and "Brandt"): titles are ordinary words ("pünktliche"), so they stay vocabulary.
	 */
	TArray<FString> GetNameParts() const;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Identity", meta = (ClampMin = "0", ClampMax = "2000"))
	int32 Age = 25;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Identity")
	FString Gender = "Female"; // "Male" also gives the NPC the man model (BeginPlay).
	/** Also a good hint for what topics this NPC plausibly knows about. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Identity")
	FString Occupation = "Commoner";

	// ── Speech & Language ────────────────────────────────────────────────────

	/**
	 * The language this NPC speaks. Unless bAlwaysSpeakOwnLanguage is ticked, it's replaced at BeginPlay (and when the
	 * player switches) by the language the player is learning, so most NPCs speak the player's chosen language.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Speech")
	ELearningLanguage Language = ELearningLanguage::English;

	/**
	 * Keep Language as set here instead of switching to the player's learning language (e.g. English-speaking helpers).
	 * Quests only come from NPCs who speak the learning language, so a fixed-language NPC gives quests only to
	 * players learning that language.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Speech", meta = (DisplayName = "Always Speak This Language"))
	bool bAlwaysSpeakOwnLanguage = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Speech")
	ENPCFormality Formality = ENPCFormality::Neutral;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Speech")
	ENPCLanguageDifficulty LanguageDifficulty = ENPCLanguageDifficulty::Everyday;
	/** Free-text speech habits passed to the API, e.g. "ends questions with 'eh?'", "often mentions the sea". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Speech", meta=(MultiLine="true"))
	FString VerbalTics;

	// ── Disposition ──────────────────────────────────────────────────────────
	// How the NPC feels about the player. DispositionScore is the source of truth;
	// Disposition is a coarse label derived from it, which is easier for the LLM to act on.

	/** Derived from DispositionScore at BeginPlay and whenever ModifyDisposition is called. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Disposition")
	ENPCDisposition Disposition = ENPCDisposition::Indifferent;
	/**
	 * -100 (hostile) to 100 (devoted). At or below MinDispositionScoreToShare (Project Settings) the NPC
	 * refuses to share quest information. Completing this NPC's quests raises it by QuestRewardDisposition.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Disposition", meta=(ClampMin="-100.00",ClampMax="100.00"))
	float DispositionScore = 70.f;
	/** Adds Delta to the score (clamped to -100..100) and updates the Disposition label. */
	UFUNCTION(BlueprintCallable, Category = "NPC|Disposition")
	void ModifyDisposition(float Delta);
	/** Maps DispositionScore onto the five Disposition bands. */
	UFUNCTION(BlueprintCallable, Category = "NPC|Disposition")
	void RecalculateDispositionEnum();

	// ── Personality ──────────────────────────────────────────────────────────

	/** Fixed personality; colours every line the API writes for this NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Personality")
	ENPCTemperament Temperament = ENPCTemperament::Stoic;
	/**
	 * How the NPC feels right now. The value set here is the starting mood. With bMoodChanges on, it drifts during
	 * play (weighted by Temperament) and reacts to conversations (see UDialogueSubsystem). Sent with every API request.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Personality")
	ENPCMood Mood = ENPCMood::Neutral;
	/** Lets Mood change over time and after conversations. Untick for an NPC whose mood should never change. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Personality", meta=(DisplayName="Mood Changes Over Time"))
	bool bMoodChanges = true;
	/** Seconds between mood changes, picked at random in this range (X = min, Y = max). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Personality", meta=(EditCondition="bMoodChanges"))
	FVector2D MoodChangeInterval = FVector2D(120.f, 300.f);
	/** Sets Mood and holds it for a full interval before it drifts again. */
	UFUNCTION(BlueprintCallable, Category = "NPC|Personality")
	void SetMood(ENPCMood NewMood);
	/** A random mood that suits this NPC's Temperament (a cheerful NPC is mostly content, a gloomy one often bored). */
	UFUNCTION(BlueprintCallable, Category = "NPC|Personality")
	ENPCMood RollMood() const;

	// ── Quests & Knowledge ───────────────────────────────────────────────────

	/**
	 * Things this NPC can be asked about. Other NPCs of the same language may send the player here to ask.
	 * In mock mode quests are built only from these; with the API they're sent as hints and the API may invent topics.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Quest")
	TArray<FNPCTopic> KnownTopics;
	/** Whether this NPC hands out "go ask X about Y" quests. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Quest")
	bool bCanGiveQuests = true;
	/** Disposition change applied when the player completes this NPC's quest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Quest")
	float QuestRewardDisposition = 10.f;
	/** Scripted lines used when the API is in mock mode or unreachable. Write them in this NPC's Language. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Quest")
	FNPCDialogueLines DialogueLines;

	UFUNCTION(BlueprintPure, Category = "NPC|Quest")
	bool SpeaksLanguage(ELearningLanguage InLanguage) const { return Language == InLanguage; }

	UFUNCTION(BlueprintPure, Category = "NPC|Quest")
	bool SpeaksSameLanguageAs(const ACharacter_NPC* Other) const;

	/** False if the NPC dislikes the player too much to share what they know (see Project Settings > Language Game). */
	UFUNCTION(BlueprintPure, Category = "NPC|Quest")
	bool WillShareInformation() const;

	/**
	 * Stable ID sent to the API to identify this NPC. The API echoes it back as target_id when it picks
	 * this NPC as a quest target. Uses the actor's unique object name, which is stable for a play session.
	 */
	UFUNCTION(BlueprintPure, Category = "NPC|Quest")
	FString GetNPCId() const { return GetName(); }

	/** Fills {Giver}, {Target}, {Topic} placeholders in a scripted line. */
	static FString FormatQuestLine(const FString& Template, const FNPCQuest& Quest);

	// ── Conversation ─────────────────────────────────────────────────────────

	/**
	 * Conversation with the player, oldest first, saved between sessions. Only the most recent lines are
	 * sent to the API with each reply (HistoryLinesSentToApi in Project Settings); MemorySummary covers the rest.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "NPC|Dialogue")
	TArray<FDialogueTurn> ConversationHistory;
	/** How many lines are stored. The oldest are dropped beyond this (they should already be in the summary). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Dialogue", meta = (ClampMin = "0"))
	int32 MaxHistoryTurns = 200;

	/**
	 * The NPC's long-term memory of the player: a short running summary written by the API
	 * (/memory/summarize), sent with every reply request. Saved between sessions.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "NPC|Dialogue")
	FString MemorySummary;

	/**
	 * The words of this NPC's most recent line, as tokenized by the API (/dialogue/reply's optional "words").
	 * Empty if the API didn't provide them (or offline), in which case the line is split on spaces.
	 * Set just before the line is handed to the UI, so it always matches the line on screen.
	 */
	TArray<FString> LastLineWords;

	/**
	 * Part of speech of each word in LastLineWords ("noun", "verb", ...), from /dialogue/reply's optional
	 * "word_forms" (an extension of the contract). Empty if the API didn't provide them.
	 */
	TMap<FString, FString> LastLineWordPos;

	/** Gender of the nouns (and the nouns adjectives describe) in LastLineWords, from "word_forms". Colours the words. */
	TMap<FString, FString> LastLineWordGender;

	/** Lines added since the summary was last updated. Drives when the next summary update happens. */
	int32 UnsummarizedLines = 0;
	/** True while a summary update request is in flight, so only one runs at a time per NPC. */
	bool bSummaryPending = false;

	/** Appends a line to ConversationHistory (called by UDialogueSubsystem for both sides) and schedules a save. */
	void AddToHistory(bool bFromPlayer, const FString& Text);

	/** Stops wandering and turns to face the player. Called by the HUD when the dialogue opens. */
	void BeginConversation(AActor* With);
	/**
	 * Lets the NPC resume wandering after a short pause, and updates its memory summary with what was
	 * just said. Called by the HUD when the dialogue closes.
	 */
	void EndConversation();
	UFUNCTION(BlueprintPure, Category = "NPC|Dialogue")
	bool IsInConversation() const { return bInConversation; }

	// ── Movement ─────────────────────────────────────────────────────────────

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Movement")
	ENPCMovementMode MovementMode = ENPCMovementMode::Stationed;
	/** How far from its starting point the NPC wanders. Requires a NavMeshBoundsVolume in the level. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Movement", meta = (EditCondition = "MovementMode == ENPCMovementMode::Wander", ClampMin = "100"))
	float WanderRadius = 800.f;
	/** Shortest pause (seconds) after arriving before walking somewhere else. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Movement", meta = (EditCondition = "MovementMode == ENPCMovementMode::Wander", ClampMin = "0"))
	float WanderPauseMin = 2.f;
	/** Longest pause (seconds); each pause is a random value between min and max. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Movement", meta = (EditCondition = "MovementMode == ENPCMovementMode::Wander", ClampMin = "0"))
	float WanderPauseMax = 6.f;
	/** Applied to CharacterMovement's MaxWalkSpeed at BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Movement", meta = (ClampMin = "10"))
	float WalkSpeed = 150.f;

	// ── Animation & Emotes ───────────────────────────────────────────────────

	/** Plays Idle / Walk and the emotes. Animation assets and timings are set on this component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NPC|Animation")
	TObjectPtr<UCharacterAnimComponent> CharacterAnimation;

	/**
	 * Builds the modular body / outfit / face / hair at BeginPlay (random per BaseName unless set here, body from
	 * Gender) and runs blinking, talking and emote faces.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NPC|Animation")
	TObjectPtr<class UCharacterAppearanceComponent> CharacterAppearance;

	/** A new random look (skin, outfit, hair, face) every time the game starts. Off: the same look every session. Parts
	 *  set by hand on CharacterAppearance still win either way; the body always follows Gender. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Appearance")
	bool bNewLookEachRun = true;

	/** Play an emote on every line the NPC says. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Animation")
	bool bEmoteOnLines = true;

	/**
	 * Called by UDialogueSubsystem as each of this NPC's lines is shown: picks an emote with ChooseEmote and
	 * queues it (so it follows the hello wave instead of cutting it off). Suggested is the API's "emotion" for
	 * the line (None if it gave none).
	 */
	void ReactToLine(ENPCDialogueBeat Beat, ECharacterEmote Suggested);

	/**
	 * Picks the emote for a line. Default: the API's suggestion if it gave one, otherwise one
	 * picked from the beat, coloured by Disposition, Temperament and Mood. Override in Blueprint to customise.
	 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "NPC|Animation")
	ECharacterEmote ChooseEmote(ENPCDialogueBeat Beat, ECharacterEmote Suggested);

	/** "overjoyed", "head_shake", ... (the names the API uses), and back. Unknown strings give None. */
	static FString EmoteToApiName(ECharacterEmote Emote);
	static ECharacterEmote EmoteFromApiName(const FString& Name);

	// ── Prompt Construction (legacy) ─────────────────────────────────────────

	/**
	 * Builds a full persona system prompt for a local LLM. Left over from the in-process llama.cpp setup;
	 * the API now builds its own prompts from the JSON this NPC sends, so nothing in the new flow calls this.
	 */
	UFUNCTION(BlueprintCallable, Category="NPC|LLM")
	FString BuildLLMSystemPrompt(bool bIncludeMemory = true, bool bIncludeRelations = true) const;
private:
	/** Runs every 0.5s while wandering: waits, picks a random navmesh point, walks there. */
	void UpdateWander();

	/** Where the NPC was at BeginPlay. Wander points are always picked around here, so it never drifts away. */
	FVector HomeLocation = FVector::ZeroVector;
	FTimerHandle WanderTimer;
	/** World time at which the next walk starts; -1 means "no pause chosen yet". */
	double NextWanderTime = -1.0;
	bool bInConversation = false;

	/** Timer callback: picks a new mood with RollMood (waits if the NPC is mid-conversation). */
	void DriftMood();
	void ScheduleMoodDrift();
	FTimerHandle MoodTimer;
	/** Refreshes the nameplate a few times a second (the widget can't tick itself while collapsed). */
	FTimerHandle NameplateTimer;

	// Turn the enums into descriptive phrases for BuildLLMSystemPrompt.
	static FString FormalityToString(ENPCFormality Value);
	static FString LanguageDifficultyToString(ENPCLanguageDifficulty Value);
	static FString DispositionToString(ENPCDisposition Value);
	static FString TemperamentToString(ENPCTemperament Value);
	static FString MoodToString(ENPCMood Value);
};
