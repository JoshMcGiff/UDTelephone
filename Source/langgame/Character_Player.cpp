#include "Character_Player.h"

#include "Camera/CameraComponent.h"
#include "Character_NPC.h"
#include "CharacterAnimComponent.h"
#include "LangSaveSubsystem.h"
#include "Engine/GameInstance.h"
#include "CharacterAppearanceComponent.h"
#include "Components/BoxComponent.h"
#include "QuestCompassComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "InputActionValue.h"

ACharacter_Player::ACharacter_Player()
{
	PrimaryActorTick.bCanEverTick = false;

	// ── Spring arm ──────────────────────────────────────────────────────────
	// Pulls back ~450 units and pitches down ~25° for an Animal Crossing-style
	// elevated-behind view. Lag smooths out quick direction changes.
	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(RootComponent);
	SpringArm->TargetArmLength = 450.f;
	SpringArm->SetRelativeRotation(FRotator(-25.f, 0.f, 0.f));
	SpringArm->bUsePawnControlRotation = true;   // arm follows controller yaw
	SpringArm->bEnableCameraLag = true;
	SpringArm->CameraLagSpeed = 8.f;
	SpringArm->bEnableCameraRotationLag = true;
	SpringArm->CameraRotationLagSpeed = 10.f;

	// ── Camera ───────────────────────────────────────────────────────────────
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
	Camera->bUsePawnControlRotation = false;  // camera is fixed to arm end

	// ── Movement ─────────────────────────────────────────────────────────────
	// Orient-to-movement gives the Animal Crossing feel: the character spins to
	// face the direction they're walking rather than strafing.
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.f, 540.f, 0.f);
	GetCharacterMovement()->MaxWalkSpeed = 350.f;    // leisurely AC pace
	GetCharacterMovement()->BrakingDecelerationWalking = 1500.f;

	// Controller rotation is handled by the spring arm, not the mesh.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw   = false;
	bUseControllerRotationRoll  = false;

	// ── Animation ────────────────────────────────────────────────────────────
	// Walk on the move; hold still for a few seconds after stopping, then idle.
	CharacterAnimation = CreateDefaultSubobject<UCharacterAnimComponent>(TEXT("CharacterAnimation"));
	CharacterAnimation->IdleDelay = 3.f;
	CharacterAppearance = CreateDefaultSubobject<UCharacterAppearanceComponent>(TEXT("CharacterAppearance"));

	// ── Interact box ─────────────────────────────────────────────────────────
	// Positioned in front of the character; any NPC inside it is a valid target.
	InteractBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractBox"));
	InteractBox->SetupAttachment(RootComponent);
	InteractBox->SetRelativeLocation(FVector(80.f, 0.f, 0.f));
	InteractBox->SetBoxExtent(FVector(60.f, 60.f, 88.f));
	InteractBox->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	InteractBox->SetGenerateOverlapEvents(true);

	// ── Quest compass ────────────────────────────────────────────────────────
	// Floats in front of the player at knee height (the capsule's origin is at its middle, 88 cm up).
	QuestCompass = CreateDefaultSubobject<UQuestCompassComponent>(TEXT("QuestCompass"));
	QuestCompass->SetupAttachment(RootComponent);
	QuestCompass->SetRelativeLocation(FVector(140.f, 0.f, -55.f));
}

void ACharacter_Player::BeginPlay()
{
	Super::BeginPlay();

	// The character picked in an earlier session (the picker calls SetBody itself when a new one is picked).
	const UGameInstance* GI = GetGameInstance();
	const ULangSaveSubsystem* Save = GI ? GI->GetSubsystem<ULangSaveSubsystem>() : nullptr;
	// A customised look if the save has one; older saves only stored the body (the rest comes from the Blueprint / seed).
	const FCharacterAppearance Look = Save ? Save->GetPlayerAppearance() : FCharacterAppearance();
	if (Save && Save->HasChosenCharacter() && Look.Body != ECharacterBodyType::FromGender)
	{
		ApplyLook(Look);
	}
	else
	{
		SetBody(Save ? Save->GetPlayerBody() : ECharacterBody::Woman);
	}

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem =
			ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			if (DefaultMappingContext)
			{
				Subsystem->AddMappingContext(DefaultMappingContext, 0);
			}
			EnsureUIInput();
			if (UIMappingContext && !Subsystem->HasMappingContext(UIMappingContext))
			{
				Subsystem->AddMappingContext(UIMappingContext, 1);
			}
		}
	}
}

void ACharacter_Player::SetBody(ECharacterBody Body)
{
	// The rest of the look is set on the CharacterAppearance component in the Blueprint (0s are random, seed "Player").
	if (!CharacterAppearance->ApplyAppearance(TEXT("Player"), Body == ECharacterBody::Man))
	{
		CharacterAnimation->SetBody(Body);
	}
}

void ACharacter_Player::ApplyLook(const FCharacterAppearance& Look)
{
	const bool bMan = Look.Body == ECharacterBodyType::Man;
	CharacterAppearance->Appearance = Look;
	if (!CharacterAppearance->ApplyAppearance(TEXT("Player"), bMan))
	{
		CharacterAnimation->SetBody(bMan ? ECharacterBody::Man : ECharacterBody::Woman);
	}
}

void ACharacter_Player::BeginDialogueView(const FVector& Focus, float FovScale)
{
	AController* C = GetController();
	if (!C)
	{
		return;
	}
	if (!bInDialogueView)
	{
		bInDialogueView = true;
		RotationBeforeDialogue = C->GetControlRotation();
		FovBeforeDialogue = Camera->FieldOfView;
	}
	Camera->SetFieldOfView(FovBeforeDialogue * FovScale);

	// Turn (yaw only, the tilt stays as set up) so the camera looks at Focus. The camera sits to the side of the point
	// the arm pivots on, so the arm has to aim that far to the other side of Focus. The sideways distance comes from the
	// set-up offsets (socket offset + the camera's own position on the arm + target offset), not the camera's current
	// position: with camera lag that is still easing from wherever the player last looked, which skewed the aim.
	const FVector Pivot = SpringArm->GetComponentLocation();
	FVector ToFocus = Focus - Pivot;
	ToFocus.Z = 0.f;
	if (!ToFocus.Normalize())
	{
		return;
	}
	const FVector Side = FVector::CrossProduct(FVector::UpVector, ToFocus); // the camera's right once it faces Focus
	const float Lateral = SpringArm->SocketOffset.Y + Camera->GetRelativeLocation().Y
		+ FVector::DotProduct(SpringArm->TargetOffset, Side);              // TargetOffset is in world space
	FVector Aim = Focus - Side * Lateral - Pivot;
	Aim.Z = 0.f;
	FRotator R = C->GetControlRotation();
	R.Yaw = Aim.Rotation().Yaw;
	C->SetControlRotation(R); // camera rotation lag eases the turn
}

void ACharacter_Player::EndDialogueView()
{
	if (!bInDialogueView)
	{
		return;
	}
	bInDialogueView = false;
	Camera->SetFieldOfView(FovBeforeDialogue);
	if (AController* C = GetController())
	{
		C->SetControlRotation(RotationBeforeDialogue); // back to the view the player had before talking
	}
}

void ACharacter_Player::EnsureUIInput()
{
	if (UIMappingContext)
	{
		return;
	}
	UIMappingContext = NewObject<UInputMappingContext>(this, TEXT("UIMappingContext"));

	// Each action is only created (and mapped) here if the Blueprint didn't supply one.
	// A plain UInputAction defaults to a boolean (digital) value, which is what a key press needs.
	if (!JournalAction)
	{
		JournalAction = NewObject<UInputAction>(this, TEXT("IA_Journal_Default"));
		UIMappingContext->MapKey(JournalAction, EKeys::J);
	}
	if (!MenuAction)
	{
		MenuAction = NewObject<UInputAction>(this, TEXT("IA_Menu_Default"));
		UIMappingContext->MapKey(MenuAction, EKeys::M);
	}
}

void ACharacter_Player::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		if (MoveAction)
		{
			EIC->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ACharacter_Player::Move);
		}
		if (LookAction)
		{
			EIC->BindAction(LookAction, ETriggerEvent::Triggered, this, &ACharacter_Player::Look);
		}
		if (InteractAction)
		{
			EIC->BindAction(InteractAction, ETriggerEvent::Started, this, &ACharacter_Player::TryInteract);
		}

		// Possession can happen before or after BeginPlay, so make sure the J / M actions exist here too.
		EnsureUIInput();
		EIC->BindAction(JournalAction, ETriggerEvent::Started, this, &ACharacter_Player::ToggleJournal);
		EIC->BindAction(MenuAction, ETriggerEvent::Started, this, &ACharacter_Player::ToggleMenu);

		if (APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			if (UEnhancedInputLocalPlayerSubsystem* Subsystem =
				ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
			{
				if (!Subsystem->HasMappingContext(UIMappingContext))
				{
					Subsystem->AddMappingContext(UIMappingContext, 1);
				}
			}
		}
	}
}

// ── Input handlers ────────────────────────────────────────────────────────────

void ACharacter_Player::Move(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	if (!Controller || Axis.IsNearlyZero())
	{
		return;
	}

	// Derive forward/right from the camera's actual world rotation so movement
	// is always relative to what the player sees, not the controller rotation.
	const FRotator CameraYaw(0.f, Camera->GetComponentRotation().Yaw, 0.f);
	const FVector  Forward = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::X);
	const FVector  Right   = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::Y);

	AddMovementInput(Forward, Axis.X);
	AddMovementInput(Right,   Axis.Y);
}

void ACharacter_Player::Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	// Only horizontal (yaw) — vertical pitch is locked for the AC feel.
	AddControllerYawInput(Axis.X);
}

void ACharacter_Player::BeginConversation(AActor* With)
{
	if (With)
	{
		// Yaw only. Orient-to-movement leaves the rotation alone while standing still, so this sticks.
		const FVector ToOther = With->GetActorLocation() - GetActorLocation();
		SetActorRotation(FRotator(0.f, ToOther.Rotation().Yaw, 0.f));
	}
	if (CharacterAnimation)
	{
		CharacterAnimation->PlayEmote(ECharacterEmote::Wave);
	}
}

void ACharacter_Player::TryInteract()
{
	ACharacter_NPC* Target = FindInteractTarget();
	OnInteract.Broadcast(Target);
}

// ── Interaction helper ────────────────────────────────────────────────────────

ACharacter_NPC* ACharacter_Player::FindInteractTarget() const
{
	TArray<AActor*> Overlapping;
	InteractBox->GetOverlappingActors(Overlapping, ACharacter_NPC::StaticClass());

	ACharacter_NPC* Best    = nullptr;
	float           BestDistSq = FLT_MAX;

	for (AActor* Actor : Overlapping)
	{
		const float DistSq = FVector::DistSquared(GetActorLocation(), Actor->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best       = Cast<ACharacter_NPC>(Actor);
		}
	}

	return Best;
}
