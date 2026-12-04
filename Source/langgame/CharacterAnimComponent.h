/*
 * CharacterAnimComponent
 *
 * Plays a character's animations without needing an Animation Blueprint. Used by both the player and NPCs.
 *   - Locomotion: Walk while moving. After stopping, the character holds still for IdleDelay seconds,
 *     then the Idle loop starts.
 *   - Emotes: one-shot reactions (wave, laugh, angry, ...) played on top of locomotion. PlayEmote cuts in
 *     straight away; QueueEmote waits for the current emote to finish.
 *
 * All animations come from models/make_animations.py (models/character.fbx), imported into /Game/NPCs. The
 * defaults point at those import paths; override any of them per Blueprint or instance.
 *
 * Two ways the animations are played:
 *   - Mesh in "Use Animation Blueprint" mode (with an AnimBP set): the AnimBP handles locomotion and emotes
 *     play as dynamic montages in EmoteSlotName (the AnimGraph needs a Slot node for it).
 *   - Otherwise: the component puts the animations straight on the mesh (single-node mode). Emotes and Idle
 *     start and end on the rest pose, so swapping between them doesn't pop.
 */
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "CharacterAnimComponent.generated.h"

class UAnimSequenceBase;
class USkeletalMesh;
class USkeletalMeshComponent;

/** The two playable bodies (character picker). The modular parts are in UCharacterAppearanceComponent. */
UENUM(BlueprintType)
enum class ECharacterBody : uint8
{
	Woman,
	Man,
};

/**
 * A one-shot body-language reaction. Each one matches an action built by models/make_animations.py,
 * imported as /Game/NPCs/character_Anim_Armature_<Name>.
 */
UENUM(BlueprintType)
enum class ECharacterEmote : uint8 {
	None,
	Wave,       // hello
	Overjoyed,  // hops with both arms up
	Laugh,
	Clap,       // applause / well done
	Loving,     // hands clasped to chest, dreamy sway
	Angry,      // stiff arms, stomps
	Thinking,   // hand to chin
	Shocked,    // recoil, arms flung out
	Scared,     // cowers behind raised arms
	Sad,        // sigh and slump
	Nod,        // yes / agreed
	HeadShake,  // no
	Shrug,      // who knows?
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEmoteStarted, ECharacterEmote, Emote);

UCLASS(ClassGroup = (Animation), meta = (BlueprintSpawnableComponent))
class LANGGAME_API UCharacterAnimComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCharacterAnimComponent();

	/** If false, the component never touches the mesh's animation (emotes still play if there's an AnimBP). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation")
	bool bDriveAnimations = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> IdleAnimation;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> WalkAnimation;
	/** One animation per emote. Missing ones are skipped (with one log warning each). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation")
	TMap<ECharacterEmote, TSoftObjectPtr<UAnimSequenceBase>> EmoteAnimations;

	/**
	 * Held "still thinking" loop (hand at chin), played between Thinking's raise and its lowering while the
	 * character waits on something (an NPC's reply being generated). See StartThinking.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation")
	TSoftObjectPtr<UAnimSequenceBase> ThinkingLoopAnimation;
	/** Time into the Thinking emote where the hand is fully up (the loop starts here). make_animations.py: frame 16. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation", meta = (ClampMin = "0"))
	float ThinkingHoldTime = 16.f / 30.f;
	/** Time into the Thinking emote where the hand starts coming down (played from here to the end). Frame 66. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation", meta = (ClampMin = "0"))
	float ThinkingReleaseTime = 66.f / 30.f;

	/** Seconds standing still (holding the rest pose) before the Idle loop starts. 0 = straight away. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation", meta = (ClampMin = "0"))
	float IdleDelay = 0.f;
	/** Ground speed (cm/s) above which the character counts as walking. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation", meta = (ClampMin = "0"))
	float WalkAnimSpeedThreshold = 10.f;
	/** Walk play rate per cm/s of speed; 0 = always 1.0. Tune so the feet don't slide. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation", meta = (ClampMin = "0"))
	float WalkPlayRatePerSpeed = 0.f;

	/** AnimBP mode only: the slot emotes play in, and their blend in/out time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation")
	FName EmoteSlotName = TEXT("DefaultSlot");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation", meta = (ClampMin = "0"))
	float EmoteBlendTime = 0.2f;

	/** Fires whenever an emote starts, e.g. to swap face textures or spawn hearts / steam / sweat drops. */
	UPROPERTY(BlueprintAssignable, Category = "Animation")
	FOnEmoteStarted OnEmoteStarted;

	/** Plays an emote now, cutting off any current one. None stops the current emote. */
	UFUNCTION(BlueprintCallable, Category = "Animation")
	void PlayEmote(ECharacterEmote Emote);

	/**
	 * Plays an emote once the current one finishes (straight away if none is playing). Only one emote waits:
	 * queueing another replaces it. Asking for the emote that's already playing does nothing.
	 */
	UFUNCTION(BlueprintCallable, Category = "Animation")
	void QueueEmote(ECharacterEmote Emote);

	UFUNCTION(BlueprintPure, Category = "Animation")
	ECharacterEmote GetCurrentEmote() const { return CurrentEmote; }

	/**
	 * Starts thinking until StopThinking: raises the hand (Thinking), then holds it with ThinkingLoop for as long
	 * as needed. Waits for any emote already playing (e.g. the hello wave) to finish first.
	 */
	UFUNCTION(BlueprintCallable, Category = "Animation")
	void StartThinking();

	/** Ends thinking: plays the rest of Thinking (hand down), then any queued emote (e.g. the reply's reaction). */
	UFUNCTION(BlueprintCallable, Category = "Animation")
	void StopThinking();

	UFUNCTION(BlueprintPure, Category = "Animation")
	bool IsThinking() const { return bThinkingWanted || ThinkPhase != EThinkPhase::None; }

	/** The most recent emote started (still set after it finishes). */
	UFUNCTION(BlueprintPure, Category = "Animation")
	ECharacterEmote GetLastEmote() const { return LastEmote; }

	/**
	 * Fallback for when the modular character is off or not imported (see UCharacterAppearanceComponent).
	 * Swaps the owner's model and all its animations. Woman means whatever the Blueprint set up (its mesh and the
	 * animations on this component), so per-Blueprint choices survive switching to Man and back. Call after BeginPlay.
	 */
	UFUNCTION(BlueprintCallable, Category = "Animation")
	void SetBody(ECharacterBody Body);


	/**
	 * Points Idle / Walk / ThinkingLoop / every emote at <AssetPrefix><Action> (e.g. "/Game/Characters/Modular/Anims/A_Char_"
	 * -> A_Char_Idle) and loads them. Used by UCharacterAppearanceComponent when it swaps in the modular body, whose
	 * skeleton the old /Game/NPCs animations don't fit. Locomotion picks the new clips up on the next tick.
	 */
	void UseAnimationSet(const FString& AssetPrefix);

	/** The modular body mesh for a body type (/Game/Characters/Modular/Meshes/SK_Body_M|F), or null if not imported. */
	static USkeletalMesh* LoadBodyMesh(ECharacterBody Body);

	/** The modular animation for an action (A_Char_<Action>). Both bodies share one skeleton, so Body doesn't change it. */
	static TSoftObjectPtr<UAnimSequenceBase> BodyAnim(ECharacterBody Body, const FString& Action);

protected:
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	/** Loads every animation now, so the first emote doesn't hitch mid-conversation. */
	void PreloadAnims();

	ECharacterBody CurrentBody = ECharacterBody::Woman;
	/** The Blueprint's own mesh and animations, kept while another body is on. */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMesh> OwnMesh;
	TSoftObjectPtr<UAnimSequenceBase> OwnIdle;
	TSoftObjectPtr<UAnimSequenceBase> OwnWalk;
	TSoftObjectPtr<UAnimSequenceBase> OwnThinkingLoop;
	TMap<ECharacterEmote, TSoftObjectPtr<UAnimSequenceBase>> OwnEmotes;

	enum class ELocomotion : uint8 { Unset, Walk, Still, Idle };
	/** Raising = Thinking up to ThinkingHoldTime; Looping = ThinkingLoop; Releasing = rest of Thinking. */
	enum class EThinkPhase : uint8 { None, Raising, Looping, Releasing };

	void BeginThinkRaise();
	void EnterThinkLoop();

	USkeletalMeshComponent* GetMesh() const;
	/** True if the mesh runs an Animation Blueprint (emotes then go through a montage slot). */
	bool UsesAnimBlueprint() const;
	/** Loads (once) and returns the animation for a soft reference; logs once if it's missing. */
	UAnimSequenceBase* ResolveAnim(const TSoftObjectPtr<UAnimSequenceBase>& Ref);
	/** No-AnimBP mode: Walk / hold still / Idle, when no emote is playing. */
	void UpdateLocomotion();
	void FinishEmote();

	ECharacterEmote CurrentEmote = ECharacterEmote::None;
	ECharacterEmote LastEmote = ECharacterEmote::None;
	ECharacterEmote PendingEmote = ECharacterEmote::None;
	FTimerHandle EmoteTimer;

	bool bThinkingWanted = false;
	EThinkPhase ThinkPhase = EThinkPhase::None;
	/** World time the Thinking raise started (to know how far into it StopThinking lands). */
	double ThinkRaiseStart = 0.0;

	ELocomotion Locomotion = ELocomotion::Unset;
	/** World time the character last moved. Starts far in the past, so a character that spawns standing idles at once. */
	double LastMoveTime = -1.0e9;

	/** Animations loaded so far, kept referenced so they aren't garbage collected. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> LoadedAnims;
	TSet<FSoftObjectPath> MissingAnims;
};
