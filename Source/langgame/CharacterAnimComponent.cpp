/*
 * CharacterAnimComponent implementation. See CharacterAnimComponent.h for an overview.
 */
#include "CharacterAnimComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "TimerManager.h"

namespace
{
	/** The old models. Where the FBX importer puts each action: models/character.fbx -> /Game/NPCs, models/man.fbx -> /Game/NPCs/man. */
	TSoftObjectPtr<UAnimSequenceBase> OldBodyAnim(ECharacterBody Body, const FString& Action)
	{
		const bool bMan = Body == ECharacterBody::Man;
		const FString Folder = bMan ? TEXT("/Game/NPCs/man") : TEXT("/Game/NPCs");
		const FString Asset = (bMan ? FString(TEXT("man_Anim_Armature_004_")) : FString(TEXT("character_Anim_Armature_"))) + Action;
		return TSoftObjectPtr<UAnimSequenceBase>(FSoftObjectPath(FString::Printf(TEXT("%s/%s.%s"), *Folder, *Asset, *Asset)));
	}

	TSoftObjectPtr<UAnimSequenceBase> DefaultAnim(const FString& Action)
	{
		return OldBodyAnim(ECharacterBody::Woman, Action);
	}
}

void UCharacterAnimComponent::SetBody(ECharacterBody Body)
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (Body == CurrentBody || !MeshComp)
	{
		return;
	}

	USkeletalMesh* NewMesh = Body == ECharacterBody::Woman ? OwnMesh.Get() : LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/NPCs/man/man.man"));
	if (!NewMesh)
	{
		return; // Keep the current model rather than turn invisible.
	}

	// Stop anything playing: its animation belongs to the old skeleton.
	bThinkingWanted = false;
	PlayEmote(ECharacterEmote::None);

	if (Body == ECharacterBody::Woman)
	{
		IdleAnimation = OwnIdle;
		WalkAnimation = OwnWalk;
		ThinkingLoopAnimation = OwnThinkingLoop;
		EmoteAnimations = OwnEmotes;
	}
	else
	{
		OwnMesh = MeshComp->GetSkeletalMeshAsset();
		OwnIdle = IdleAnimation;
		OwnWalk = WalkAnimation;
		OwnThinkingLoop = ThinkingLoopAnimation;
		OwnEmotes = EmoteAnimations;

		IdleAnimation = OldBodyAnim(Body, TEXT("Idle"));
		WalkAnimation = OldBodyAnim(Body, TEXT("Walk"));
		ThinkingLoopAnimation = OldBodyAnim(Body, TEXT("ThinkingLoop"));
		const UEnum* EmoteEnum = StaticEnum<ECharacterEmote>();
		for (TPair<ECharacterEmote, TSoftObjectPtr<UAnimSequenceBase>>& Pair : EmoteAnimations)
		{
			Pair.Value = OldBodyAnim(Body, EmoteEnum->GetNameStringByValue(static_cast<int64>(Pair.Key)));
		}
	}
	CurrentBody = Body;

	MeshComp->Stop();
	MeshComp->SetAnimation(nullptr);
	MeshComp->SetSkeletalMesh(NewMesh);
	Locomotion = ELocomotion::Unset; // The next tick puts the right Idle / Walk on.
	PreloadAnims();
}

UCharacterAnimComponent::UCharacterAnimComponent()
{
	PrimaryComponentTick.bCanEverTick = true;

	IdleAnimation = DefaultAnim(TEXT("Idle"));
	WalkAnimation = DefaultAnim(TEXT("Walk"));
	ThinkingLoopAnimation = DefaultAnim(TEXT("ThinkingLoop"));
	const UEnum* EmoteEnum = StaticEnum<ECharacterEmote>();
	for (int32 i = 0; i < EmoteEnum->NumEnums() - 1; ++i) // -1: skip the hidden _MAX entry
	{
		const ECharacterEmote Emote = static_cast<ECharacterEmote>(EmoteEnum->GetValueByIndex(i));
		if (Emote != ECharacterEmote::None)
		{
			EmoteAnimations.Add(Emote, DefaultAnim(EmoteEnum->GetNameStringByIndex(i)));
		}
	}
}

void UCharacterAnimComponent::BeginPlay()
{
	Super::BeginPlay();
	PreloadAnims();
}

void UCharacterAnimComponent::PreloadAnims()
{
	ResolveAnim(IdleAnimation);
	ResolveAnim(WalkAnimation);
	ResolveAnim(ThinkingLoopAnimation);
	for (const TPair<ECharacterEmote, TSoftObjectPtr<UAnimSequenceBase>>& Pair : EmoteAnimations)
	{
		ResolveAnim(Pair.Value);
	}
}

void UCharacterAnimComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (bDriveAnimations && !UsesAnimBlueprint())
	{
		UpdateLocomotion();
	}
}

USkeletalMeshComponent* UCharacterAnimComponent::GetMesh() const
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	return Character ? Character->GetMesh() : GetOwner()->FindComponentByClass<USkeletalMeshComponent>();
}

bool UCharacterAnimComponent::UsesAnimBlueprint() const
{
	const USkeletalMeshComponent* MeshComp = GetMesh();
	return MeshComp && MeshComp->GetAnimationMode() == EAnimationMode::AnimationBlueprint
		&& MeshComp->AnimClass && MeshComp->GetAnimInstance();
}

USkeletalMesh* UCharacterAnimComponent::LoadBodyMesh(ECharacterBody Body)
{
	const TCHAR* Name = Body == ECharacterBody::Man ? TEXT("SK_Body_M") : TEXT("SK_Body_F");
	return LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("/Game/Characters/Modular/Meshes/%s.%s"), Name, Name));
}

TSoftObjectPtr<UAnimSequenceBase> UCharacterAnimComponent::BodyAnim(ECharacterBody Body, const FString& Action)
{
	const FString Asset = TEXT("A_Char_") + Action;
	return TSoftObjectPtr<UAnimSequenceBase>(FSoftObjectPath(FString::Printf(TEXT("/Game/Characters/Modular/Anims/%s.%s"), *Asset, *Asset)));
}

void UCharacterAnimComponent::UseAnimationSet(const FString& AssetPrefix)
{
	auto At = [&AssetPrefix](const FString& Action)
	{
		const FString Path = AssetPrefix + Action;
		return TSoftObjectPtr<UAnimSequenceBase>(FSoftObjectPath(Path + TEXT(".") + FPaths::GetBaseFilename(Path)));
	};
	IdleAnimation = At(TEXT("Idle"));
	WalkAnimation = At(TEXT("Walk"));
	ThinkingLoopAnimation = At(TEXT("ThinkingLoop"));
	const UEnum* EmoteEnum = StaticEnum<ECharacterEmote>();
	for (TPair<ECharacterEmote, TSoftObjectPtr<UAnimSequenceBase>>& Pair : EmoteAnimations)
	{
		Pair.Value = At(EmoteEnum->GetNameStringByValue(static_cast<int64>(Pair.Key)));
	}
	Locomotion = ELocomotion::Unset; // The next tick puts the right Idle / Walk on.
	PreloadAnims();
}

UAnimSequenceBase* UCharacterAnimComponent::ResolveAnim(const TSoftObjectPtr<UAnimSequenceBase>& Ref)
{
	if (Ref.IsNull()) return nullptr;
	if (UAnimSequenceBase* Loaded = Ref.Get()) return Loaded;

	const FSoftObjectPath Path = Ref.ToSoftObjectPath();
	if (MissingAnims.Contains(Path)) return nullptr; // Already warned.
	UAnimSequenceBase* Anim = Ref.LoadSynchronous();
	if (Anim)
	{
		LoadedAnims.AddUnique(Anim);
	}
	else
	{
		MissingAnims.Add(Path);
		UE_LOG(LogTemp, Warning, TEXT("[Anim] %s: animation %s not found (re-import models/character.fbx into /Game/NPCs, or set it on the Character Animation component)."),
			*GetNameSafe(GetOwner()), *Path.ToString());
	}
	return Anim;
}

void UCharacterAnimComponent::UpdateLocomotion()
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (CurrentEmote != ECharacterEmote::None || !MeshComp || !MeshComp->GetSkeletalMeshAsset()) return;

	const double Now = GetWorld()->GetTimeSeconds();
	const float Speed = GetOwner()->GetVelocity().Size2D();
	const bool bMoving = Speed > WalkAnimSpeedThreshold;
	if (bMoving)
	{
		LastMoveTime = Now;
	}
	const ELocomotion Wanted = bMoving ? ELocomotion::Walk
		: (Now - LastMoveTime < IdleDelay) ? ELocomotion::Still
		: ELocomotion::Idle;

	UAnimSingleNodeInstance* Single = MeshComp->GetSingleNodeInstance();
	UAnimSequenceBase* Anim = ResolveAnim(Wanted == ELocomotion::Walk ? WalkAnimation : IdleAnimation);
	if (!Anim) return;

	// Re-apply if the state changed, or if something else swapped the mesh's animation.
	if (Wanted != Locomotion || !Single || Single->GetAnimationAsset() != Anim)
	{
		if (Wanted == ELocomotion::Still)
		{
			// Hold Idle's first frame, which is the rest pose.
			MeshComp->PlayAnimation(Anim, false);
			MeshComp->SetPosition(0.f, false);
			MeshComp->Stop();
		}
		else
		{
			MeshComp->PlayAnimation(Anim, true); // Also switches the mesh to single-node mode.
		}
		Locomotion = Wanted;
		Single = MeshComp->GetSingleNodeInstance();
	}
	if (Single && Wanted != ELocomotion::Still)
	{
		Single->SetPlayRate(Wanted == ELocomotion::Walk && WalkPlayRatePerSpeed > 0.f ? Speed * WalkPlayRatePerSpeed : 1.f);
	}
}

void UCharacterAnimComponent::PlayEmote(ECharacterEmote Emote)
{
	GetWorld()->GetTimerManager().ClearTimer(EmoteTimer);
	ThinkPhase = EThinkPhase::None; // Any emote cuts thinking short (BeginThinkRaise sets the phase again after this).
	PendingEmote = ECharacterEmote::None;
	USkeletalMeshComponent* MeshComp = GetMesh();
	const bool bAnimBP = UsesAnimBlueprint();

	if (Emote == ECharacterEmote::None)
	{
		if (bAnimBP)
		{
			MeshComp->GetAnimInstance()->StopSlotAnimation(EmoteBlendTime, EmoteSlotName);
		}
		FinishEmote(); // Without an AnimBP, the next tick puts locomotion back on.
		return;
	}

	const TSoftObjectPtr<UAnimSequenceBase>* Ref = EmoteAnimations.Find(Emote);
	UAnimSequenceBase* Anim = Ref ? ResolveAnim(*Ref) : nullptr;
	if (!Anim || !MeshComp || !MeshComp->GetSkeletalMeshAsset()) return;

	if (bAnimBP)
	{
		// Needs a Slot node for EmoteSlotName in the AnimGraph, otherwise nothing shows.
		if (!MeshComp->GetAnimInstance()->PlaySlotAnimationAsDynamicMontage(Anim, EmoteSlotName, EmoteBlendTime, EmoteBlendTime))
		{
			return;
		}
	}
	else if (bDriveAnimations)
	{
		MeshComp->PlayAnimation(Anim, false);
		Locomotion = ELocomotion::Unset; // Locomotion is re-applied when the emote ends.
	}
	else
	{
		return;
	}

	CurrentEmote = Emote;
	LastEmote = Emote;
	GetWorld()->GetTimerManager().SetTimer(EmoteTimer, this, &UCharacterAnimComponent::FinishEmote,
		FMath::Max(Anim->GetPlayLength(), 0.05f), false);
	OnEmoteStarted.Broadcast(Emote);
}

void UCharacterAnimComponent::QueueEmote(ECharacterEmote Emote)
{
	if (Emote == ECharacterEmote::None || Emote == CurrentEmote)
	{
		return;
	}
	if (CurrentEmote == ECharacterEmote::None)
	{
		PlayEmote(Emote);
	}
	else
	{
		PendingEmote = Emote;
	}
}

void UCharacterAnimComponent::FinishEmote()
{
	CurrentEmote = ECharacterEmote::None;
	ThinkPhase = EThinkPhase::None;
	if (bThinkingWanted)
	{
		// StartThinking was waiting for this emote (e.g. the hello wave) to end. A queued emote (e.g. the reaction
		// to a line that has arrived but isn't on screen yet) waits until the thinking is over.
		BeginThinkRaise();
		return;
	}
	const ECharacterEmote Next = PendingEmote;
	PendingEmote = ECharacterEmote::None;
	if (Next != ECharacterEmote::None)
	{
		PlayEmote(Next);
	}
}

// ---------------------------------------------------------------------------
// Thinking: Thinking (raise) -> ThinkingLoop (as long as needed) -> rest of Thinking (lower)
// ---------------------------------------------------------------------------

void UCharacterAnimComponent::StartThinking()
{
	bThinkingWanted = true;
	if (ThinkPhase == EThinkPhase::Raising || ThinkPhase == EThinkPhase::Looping)
	{
		return; // Already thinking.
	}
	if (CurrentEmote == ECharacterEmote::None)
	{
		BeginThinkRaise();
	}
	// Otherwise FinishEmote starts it when the current emote ends.
}

void UCharacterAnimComponent::BeginThinkRaise()
{
	const ECharacterEmote Queued = PendingEmote; // PlayEmote clears it; keep it for after the thinking.
	PlayEmote(ECharacterEmote::Thinking);
	PendingEmote = Queued;
	if (CurrentEmote != ECharacterEmote::Thinking)
	{
		bThinkingWanted = false; // Couldn't play it (missing animation, no mesh).
		return;
	}
	ThinkPhase = EThinkPhase::Raising;
	ThinkRaiseStart = GetWorld()->GetTimeSeconds();
	// Swap to the loop once the hand is up (replaces PlayEmote's end-of-emote timer).
	GetWorld()->GetTimerManager().SetTimer(EmoteTimer, this, &UCharacterAnimComponent::EnterThinkLoop, FMath::Max(ThinkingHoldTime, 0.05f), false);
}

void UCharacterAnimComponent::EnterThinkLoop()
{
	if (!bThinkingWanted)
	{
		StopThinking(); // Stopped during the raise: lower the hand.
		return;
	}
	USkeletalMeshComponent* MeshComp = GetMesh();
	UAnimSequenceBase* Loop = ResolveAnim(ThinkingLoopAnimation);
	if (!Loop || !MeshComp)
	{
		// No loop animation: let Thinking play out; FinishEmote raises it again while still wanted.
		const TSoftObjectPtr<UAnimSequenceBase>* Ref = EmoteAnimations.Find(ECharacterEmote::Thinking);
		const UAnimSequenceBase* Thinking = Ref ? Ref->Get() : nullptr;
		const float Rest = Thinking ? Thinking->GetPlayLength() - ThinkingHoldTime : 0.05f;
		ThinkPhase = EThinkPhase::Releasing;
		GetWorld()->GetTimerManager().SetTimer(EmoteTimer, this, &UCharacterAnimComponent::FinishEmote, FMath::Max(Rest, 0.05f), false);
		return;
	}
	if (UsesAnimBlueprint())
	{
		MeshComp->GetAnimInstance()->PlaySlotAnimationAsDynamicMontage(Loop, EmoteSlotName, 0.1f, 0.1f, 1.f, 100000);
	}
	else
	{
		MeshComp->PlayAnimation(Loop, true);
	}
	ThinkPhase = EThinkPhase::Looping; // No timer: loops until StopThinking.
}

void UCharacterAnimComponent::StopThinking()
{
	bThinkingWanted = false;
	UWorld* World = GetWorld();
	const TSoftObjectPtr<UAnimSequenceBase>* Ref = EmoteAnimations.Find(ECharacterEmote::Thinking);
	UAnimSequenceBase* Thinking = Ref ? ResolveAnim(*Ref) : nullptr;
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (!World || !Thinking || !MeshComp)
	{
		if (ThinkPhase != EThinkPhase::None) FinishEmote();
		return;
	}

	switch (ThinkPhase)
	{
	case EThinkPhase::Raising:
	{
		// Hand still on its way up: let Thinking run straight through to the end (it lowers by itself).
		const float Elapsed = static_cast<float>(World->GetTimeSeconds() - ThinkRaiseStart);
		ThinkPhase = EThinkPhase::Releasing;
		World->GetTimerManager().SetTimer(EmoteTimer, this, &UCharacterAnimComponent::FinishEmote,
			FMath::Max(Thinking->GetPlayLength() - Elapsed, 0.05f), false);
		break;
	}
	case EThinkPhase::Looping:
		// Hand is up in the loop: play Thinking from where the hand starts coming down.
		if (UsesAnimBlueprint())
		{
			MeshComp->GetAnimInstance()->StopSlotAnimation(EmoteBlendTime, EmoteSlotName);
			FinishEmote();
			return;
		}
		MeshComp->PlayAnimation(Thinking, false);
		MeshComp->SetPosition(ThinkingReleaseTime, false);
		ThinkPhase = EThinkPhase::Releasing;
		World->GetTimerManager().SetTimer(EmoteTimer, this, &UCharacterAnimComponent::FinishEmote,
			FMath::Max(Thinking->GetPlayLength() - ThinkingReleaseTime, 0.05f), false);
		break;
	default:
		break; // Not started yet (waiting on another emote) or already lowering: clearing the flag is enough.
	}
}
