#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "InputActionValue.h"
#include "Character_Player.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UInputMappingContext;
class UInputAction;
class UBoxComponent;
class ACharacter_NPC;
class UCharacterAnimComponent;
enum class ECharacterBody : uint8;
struct FCharacterAppearance;

/**
 * Delegate fired when the player presses the interact key (E; set by InteractAction's mapping).
 * Target is the nearest interactable actor within InteractRange, or nullptr if none.
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPlayerInteract, AActor*, Target);

/** Fired when the player presses a UI key (journal: J, menu: M). The HUD listens and opens/closes the screen. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnPlayerUIKey);

/**
 * ACharacter_Player
 *
 * Third-person player character with Animal Crossing-style movement:
 *   - Character mesh orients to movement direction (no strafe)
 *   - Camera follows from behind at a fixed elevation angle
 *   - Camera yaw orbits freely; pitch is locked
 *   - Interact key (E) fires the OnInteract delegate with the nearest actor in range
 *
 * Assign DefaultMappingContext, MoveAction, LookAction, and InteractAction
 * in the derived Blueprint (BP_Character_Player).
 */
UCLASS()
class LANGGAME_API ACharacter_Player : public ACharacter
{
	GENERATED_BODY()

public:
	/** Returns the nearest NPC overlapping InteractBox, or nullptr. Also used by the HUD's "E  Talk to" prompt. */
	ACharacter_NPC* FindInteractTarget() const;

	ACharacter_Player();

	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	/** Fired when the player presses Interact (E). Target may be nullptr. */
	UPROPERTY(BlueprintAssignable, Category = "Interaction")
	FOnPlayerInteract OnInteract;

	/** Fired when the player presses the journal key (J by default). */
	UPROPERTY(BlueprintAssignable, Category = "Interaction")
	FOnPlayerUIKey OnToggleJournal;

	/** Fired when the player presses the menu key (M by default). */
	UPROPERTY(BlueprintAssignable, Category = "Interaction")
	FOnPlayerUIKey OnToggleMenu;

	/**
	 * Turns to face the NPC and waves hello. Called by the HUD when a conversation opens
	 * (the NPC waves back in ACharacter_NPC::BeginConversation).
	 */
	void BeginConversation(AActor* With);

	UCharacterAnimComponent* GetCharacterAnimation() const { return CharacterAnimation; }

	/** Switches the player to the character from the picker: modular if imported, else the old models. */
	void SetBody(ECharacterBody Body);
	/** Dresses the player in a look from the character customiser (Body must be Man or Woman). */
	void ApplyLook(const FCharacterAppearance& Look);

	/**
	 * Conversation view: the normal camera only turns (yaw) to aim at Focus and narrows its field of view to FovScale.
	 * Its sideways offset from the player is allowed for, so Focus lands mid-screen. EndDialogueView restores the
	 * view direction and field of view the player had before.
	 */
	void BeginDialogueView(const FVector& Focus, float FovScale);
	void EndDialogueView();

protected:
	virtual void BeginPlay() override;

	// ── Input assets (assign in Blueprint) ──────────────────────────────────

	/** Mapping context applied on possession. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	/** 2D axis action: W/S = forward/back, A/D = left/right. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> MoveAction;

	/** 2D axis action: mouse X = camera yaw, mouse Y ignored (pitch locked). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> LookAction;

	/**
	 * Boolean action for interacting (starts/ends conversations). Its key is set in DefaultMappingContext
	 * (currently E), not in code.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> InteractAction;

	/**
	 * Opens/closes the quest journal. Optional: if left empty, an action bound to J is created at runtime.
	 * If you assign your own, map its key in DefaultMappingContext.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> JournalAction;

	/** Opens/closes the menu. Optional: if left empty, an action bound to M is created at runtime. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> MenuAction;

	// ── Camera ──────────────────────────────────────────────────────────────

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UCameraComponent> Camera;

	/** Saved by BeginDialogueView, restored by EndDialogueView. */
	bool bInDialogueView = false;
	FRotator RotationBeforeDialogue = FRotator::ZeroRotator;
	float FovBeforeDialogue = 90.f;

	// ── Animation ────────────────────────────────────────────────────────────

	/**
	 * Walk while moving; after standing still for IdleDelay seconds (3 by default), the Idle loop.
	 * Animation assets default to the /Game/NPCs ones and can be changed on the component.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Animation")
	TObjectPtr<UCharacterAnimComponent> CharacterAnimation;

	/** Modular body / outfit / face / hair. Set the look on this component in the Blueprint (0s are random, seed "Player"). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Animation")
	TObjectPtr<class UCharacterAppearanceComponent> CharacterAppearance;

	// ── Interaction ──────────────────────────────────────────────────────────

	/** Box trigger in front of the player — any NPC overlapping this is a valid interact target. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Interaction")
	TObjectPtr<UBoxComponent> InteractBox;

	/** Arrow in front of the player pointing at the NPC the current quest needs next. Move it / resize it in the Blueprint. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Quest")
	TObjectPtr<class UQuestCompassComponent> QuestCompass;

	// ── Input handlers ───────────────────────────────────────────────────────

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void TryInteract();
	void ToggleJournal() { OnToggleJournal.Broadcast(); }
	void ToggleMenu() { OnToggleMenu.Broadcast(); }

private:
	/**
	 * Creates the default J / M actions (for any not assigned in the Blueprint) and a small mapping
	 * context that maps them, so the journal and menu work without creating input assets.
	 * Safe to call more than once.
	 */
	void EnsureUIInput();

	/** Holds the runtime-created J / M key mappings. Added alongside DefaultMappingContext. */
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> UIMappingContext;
};
