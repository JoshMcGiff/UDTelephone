// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "OllamaWidget.h"
#include "LanguageSelectWidget.h"
#include "CharacterSelectWidget.h"
#include "EffectsOverlayWidget.h"
#include "QuestJournalWidget.h"
#include "GameMenuWidget.h"
#include "WordLibraryWidget.h"
#include "Character_NPC.h"
#include "HUDOverlayWidget.h"
#include "LangGameHUD.generated.h"

/**
 * The HUD: owns the game's screens and decides which one has input.
 *
 *   Startup       — if no learning language is saved, shows the language picker; then, if no character is saved,
 *                   the character picker (UI-only input; must choose). Quests and their lines start generating the
 *                   moment the language is picked, while the character picker is still up.
 *   Exploring     — the overlay widget (UHUDOverlayWidget): progress strip, current quest, "E  Talk to" prompt, key hints.
 *   Talking       — interact (E) near an NPC opens the dialogue panel (game + UI input, cursor visible);
 *                   interact again closes it.
 *   Journal (J)   — quest journal; movement is blocked while it's open. J or Close to exit.
 *   Menu (M)      — change language / journal / word library / reset progress / resume. M or Resume to exit.
 *   Library       — word bank browser and training, opened from the menu. Close button, J or M to exit.
 *
 * Only one of dialogue / journal / menu / picker is open at a time: opening one closes the others.
 *
 * Set as the HUD class in the game mode (BP_TestGamemode). OllamaWidgetClass must be set to BP_OllamaWidget;
 * the other widget classes default to the C++ versions, which need no Blueprint.
 */
UCLASS()
class LANGGAME_API ALangGameHUD : public AHUD
{
	GENERATED_BODY()

public:
	ALangGameHUD();

	virtual void BeginPlay() override;
	virtual void DrawHUD() override;

	/**
	 * Use the dialogue panel's layout built in C++ (UOllamaWidget::BuildLayout) and ignore OllamaWidgetClass.
	 * Untick to go back to the layout designed in the Widget Blueprint.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "UI")
	bool bUseBuiltInDialogueLayout = true;

	// Set this to your Widget Blueprint class in the editor (BP_OllamaWidget). Used when bUseBuiltInDialogueLayout is off.
	UPROPERTY(EditDefaultsOnly, Category = "UI", meta = (EditCondition = "!bUseBuiltInDialogueLayout"))
	TSubclassOf<UOllamaWidget> OllamaWidgetClass;

	/** Language picker shown on start and from the menu. The C++ class works on its own; override with a styled subclass if wanted. */
	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<ULanguageSelectWidget> LanguageSelectWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UCharacterSelectWidget> CharacterSelectWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UQuestJournalWidget> QuestJournalWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UGameMenuWidget> GameMenuWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UWordLibraryWidget> WordLibraryWidgetClass;

	/** Show the overlay while exploring: language, points, words, coins, current quest, key hints (UHUDOverlayWidget). */
	UPROPERTY(EditDefaultsOnly, Category = "UI")
	bool bDrawProgressOverlay = true;

	// ── Dialogue camera ──────────────────────────────────────────────────────
	// While talking, the player's own camera stays where it is (behind, with the player to its left) and only turns
	// to face the NPC and zooms in a little, so both are in shot. Tune these on BP_LangHUD.

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue Camera")
	bool bUseDialogueCamera = true;

	/** Minimum gap (capsule centre to centre) for a conversation: a player standing closer steps back to it first. */
	UPROPERTY(EditDefaultsOnly, Category = "Dialogue Camera", meta = (EditCondition = "bUseDialogueCamera", ClampMin = "0"))
	float DialogueStandDistance = 160.f;

	/** Field of view while talking, as a share of the normal one: a slight zoom (1 = none). */
	UPROPERTY(EditDefaultsOnly, Category = "Dialogue Camera", meta = (EditCondition = "bUseDialogueCamera", ClampMin = "0.5", ClampMax = "1"))
	float DialogueFovScale = 0.9f;

	/**
	 * Where the camera aims, between the player (0) and the NPC (1). The camera sits off to the side of the player,
	 * so aiming at the NPC itself would put the NPC off-centre; 1 centres the NPC, lower values bring the player in.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Dialogue Camera", meta = (EditCondition = "bUseDialogueCamera", ClampMin = "0", ClampMax = "1"))
	float DialogueFocusOnNpc = 0.75f;

	/** Open the dialogue panel (called via player OnInteract). */
	void OpenDialogue(AActor* Target);

	/**
	 * Quest handed in and "Finish quest" pressed: the panel hides, both characters cheer under fireworks for
	 * CelebrationSeconds, then the conversation closes. Interact (E) skips the rest.
	 */
	void CelebrateQuest(int32 Coins);

	UPROPERTY(EditDefaultsOnly, Category = "UI", meta = (ClampMin = "0"))
	float CelebrationSeconds = 2.6f;

	/** Particle effects drawn over the UI. */
	UEffectsOverlayWidget* GetEffects() const { return EffectsInstance; }

	/** Close the dialogue panel and return input to the game. */
	void CloseDialogue();

	void ToggleJournal();
	void ToggleMenu();
	/**
	 * Opens the word library. From the menu, any conversation is closed first. With bOverDialogue (the dialogue
	 * panel's W key), the conversation is only paused: the panel hides, and closing the library returns to it
	 * with the same NPC, camera and chat history.
	 */
	void OpenLibrary(bool bOverDialogue = false);

	/** bAllowCancel: false on first start (must choose), true when switching from the menu. */
	void OpenLanguagePicker(bool bAllowCancel);

	/** True while a conversation or a menu screen is open; NPC nameplates hide then, so the shot stays clean. */
	bool IsWorldUIHidden() const { return bDialogueOpen || IsMenuScreenOpen(); }

private:
	UPROPERTY()
	UOllamaWidget* OllamaWidgetInstance;

	UPROPERTY()
	TObjectPtr<UHUDOverlayWidget> OverlayInstance;

	UPROPERTY()
	TObjectPtr<UCharacterSelectWidget> CharacterSelectInstance;

	UPROPERTY()
	ULanguageSelectWidget* LanguageSelectInstance;

	UPROPERTY()
	UQuestJournalWidget* JournalInstance;

	UPROPERTY()
	UGameMenuWidget* MenuInstance;

	UPROPERTY()
	UWordLibraryWidget* LibraryInstance;

	UPROPERTY()
	TObjectPtr<UEffectsOverlayWidget> EffectsInstance;

	/** Closes the conversation at the end of CelebrateQuest. */
	FTimerHandle CelebrationTimer;

	TWeakObjectPtr<ACharacter_NPC> CurrentNPC;

	bool bDialogueOpen = false;

	/** The word library is open on top of a paused conversation (see OpenLibrary). */
	bool bLibraryOverDialogue = false;


	/** True while movement/look input is switched off for a conversation (separate from bMovementBlocked). */
	bool bDialogueInputBlocked = false;

	/** Turns the player to face the NPC and blends the view to the dialogue camera. */
	void StartDialogueCamera(ACharacter_NPC* NPC);
	/** Blends the view back to the player's own camera. */
	void StopDialogueCamera();

	/** True while the player's movement/look input is switched off for a menu screen. */
	bool bMovementBlocked = false;

	/** Shows the next first-start picker still needed (language, then character), or starts play. */
	void ContinueFirstStart();
	void OpenCharacterPicker();
	void HandleCharacterPicked(ECharacterGender Gender, const FCharacterAppearance& Look);
	/** UI-only input with the cursor on, for a picker that must be answered. */
	void EnterPickerInputMode(UUserWidget* Picker);
	void HandleLanguagePicked(ELearningLanguage Language);
	void CloseLanguagePicker();
	void CloseJournal();
	void CloseMenu();
	void CloseLibrary();
	/** Removes the journal / menu / library if open, without changing the input mode (used when switching screens). */
	void RemoveOtherScreens();

	/** Cursor on, widgets clickable, player can't walk or turn the camera. */
	void EnterMenuInputMode();
	/** Back to normal play, unless another menu screen is still open. */
	void ExitMenuInputMode();
	bool IsMenuScreenOpen() const { return CharacterSelectInstance || LanguageSelectInstance || JournalInstance || MenuInstance || LibraryInstance; }

	// Bound to ACharacter_Player's delegates.
	UFUNCTION()
	void HandleInteract(AActor* Target);
	UFUNCTION()
	void HandleToggleJournal() { ToggleJournal(); }
	UFUNCTION()
	void HandleToggleMenu() { ToggleMenu(); }
};
