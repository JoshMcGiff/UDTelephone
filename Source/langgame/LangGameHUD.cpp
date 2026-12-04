// Copyright Epic Games, Inc. All Rights Reserved.

/*
 * LangGameHUD implementation. See LangGameHUD.h for the screens and how they hand over input.
 *
 * Input modes used:
 *   - Dialogue:      Game+UI, cursor on. Movement and camera are blocked while the dialogue camera is on
 *                    (bUseDialogueCamera); the world keeps running.
 *   - Journal/menu:  Game+UI, cursor on, movement and camera blocked. Game+UI rather than UI-only so the
 *                    J / M keys still reach the player character and can close the screen again.
 *   - First pickers: UI-only. The player must choose a character, then a language, before doing anything else.
 */
#include "LangGameHUD.h"
#include "Character_Player.h"
#include "Character_NPC.h"
#include "LearnerSubsystem.h"
#include "LangSaveSubsystem.h"
#include "QuestSubsystem.h"
#include "GameSoundSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Camera/CameraComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"

ALangGameHUD::ALangGameHUD()
{
	LanguageSelectWidgetClass = ULanguageSelectWidget::StaticClass();
	CharacterSelectWidgetClass = UCharacterSelectWidget::StaticClass();
	QuestJournalWidgetClass = UQuestJournalWidget::StaticClass();
	GameMenuWidgetClass = UGameMenuWidget::StaticClass();
	WordLibraryWidgetClass = UWordLibraryWidget::StaticClass();
}

void ALangGameHUD::BeginPlay()
{
	Super::BeginPlay();
	UGameSoundSubsystem::StartMusic(this);

	APlayerController* PC = GetOwningPlayerController();
	if (!PC)
	{
		return;
	}

	// Create the dialogue widget but keep it hidden — input stays with the game.
	const TSubclassOf<UOllamaWidget> DialogueClass = bUseBuiltInDialogueLayout ? TSubclassOf<UOllamaWidget>(UOllamaWidget::StaticClass()) : OllamaWidgetClass;
	if (DialogueClass)
	{
		OllamaWidgetInstance = CreateWidget<UOllamaWidget>(PC, DialogueClass);
		if (OllamaWidgetInstance)
		{
			OllamaWidgetInstance->AddToViewport();
			OllamaWidgetInstance->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	// Effects sit above the dialogue panel and menus (0-60), below the first-start pickers (100).
	EffectsInstance = CreateWidget<UEffectsOverlayWidget>(PC, UEffectsOverlayWidget::StaticClass());
	if (EffectsInstance)
	{
		EffectsInstance->AddToViewport(90);
		EffectsInstance->SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	// Bind to the player character's key delegates.
	if (ACharacter_Player* Player = Cast<ACharacter_Player>(PC->GetPawn()))
	{
		Player->OnInteract.AddDynamic(this, &ALangGameHUD::HandleInteract);
		Player->OnToggleJournal.AddDynamic(this, &ALangGameHUD::HandleToggleJournal);
		Player->OnToggleMenu.AddDynamic(this, &ALangGameHUD::HandleToggleMenu);
	}

	// The character and language are loaded from the save file, so the pickers only appear on a fresh start.
	ContinueFirstStart();
}

// ---------------------------------------------------------------------------
// First start: language picker, then character picker
// ---------------------------------------------------------------------------

void ALangGameHUD::ContinueFirstStart()
{
	const ULangSaveSubsystem* Save = GetGameInstance()->GetSubsystem<ULangSaveSubsystem>();
	const ULearnerSubsystem* Learner = GetGameInstance()->GetSubsystem<ULearnerSubsystem>();
	// Language first: picking it starts quest + line generation (UQuestSubsystem::HandleLearningLanguageChosen), which
	// then runs in the background while the player is still choosing a character.
	if (Learner && !Learner->HasChosenLanguage())
	{
		OpenLanguagePicker(false);
	}
	else if (Save && !Save->HasChosenCharacter() && CharacterSelectWidgetClass)
	{
		OpenCharacterPicker();
	}
}

void ALangGameHUD::OpenCharacterPicker()
{
	APlayerController* PC = GetOwningPlayerController();
	if (!PC || CharacterSelectInstance)
	{
		return;
	}
	CharacterSelectInstance = CreateWidget<UCharacterSelectWidget>(PC, CharacterSelectWidgetClass);
	if (!CharacterSelectInstance)
	{
		return;
	}
	TWeakObjectPtr<ALangGameHUD> WeakThis(this);
	CharacterSelectInstance->OnCharacterPicked = [WeakThis](ECharacterGender Gender, const FCharacterAppearance& Look)
	{
		if (ALangGameHUD* Self = WeakThis.Get())
		{
			Self->HandleCharacterPicked(Gender, Look);
		}
	};
	CharacterSelectInstance->AddToViewport(100);
	EnterPickerInputMode(CharacterSelectInstance);
}

void ALangGameHUD::HandleCharacterPicked(ECharacterGender Gender, const FCharacterAppearance& Look)
{
	if (ULangSaveSubsystem* Save = GetGameInstance()->GetSubsystem<ULangSaveSubsystem>())
	{
		Save->SetPlayerCharacter(Gender, Look);
	}
	if (ACharacter_Player* Player = Cast<ACharacter_Player>(GetOwningPawn()))
	{
		Player->ApplyLook(Look);
	}
	if (CharacterSelectInstance)
	{
		CharacterSelectInstance->RemoveFromParent();
		CharacterSelectInstance = nullptr;
	}
	ExitMenuInputMode();
	ContinueFirstStart(); // Nothing left to pick normally (the language came first).
}

void ALangGameHUD::EnterPickerInputMode(UUserWidget* Picker)
{
	if (APlayerController* PC = GetOwningPlayerController())
	{
		// The player can click the picker but can't move or interact until they choose.
		PC->bShowMouseCursor = true;
		FInputModeUIOnly InputMode;
		InputMode.SetWidgetToFocus(Picker->TakeWidget());
		PC->SetInputMode(InputMode);
	}
}

// ---------------------------------------------------------------------------
// Input modes for menu screens
// ---------------------------------------------------------------------------

void ALangGameHUD::EnterMenuInputMode()
{
	APlayerController* PC = GetOwningPlayerController();
	if (!PC)
	{
		return;
	}
	PC->bShowMouseCursor = true;
	PC->SetInputMode(FInputModeGameAndUI());

	// SetIgnoreMoveInput/LookInput are counters, so they're only set once and undone once (bMovementBlocked).
	if (!bMovementBlocked)
	{
		PC->SetIgnoreMoveInput(true);
		PC->SetIgnoreLookInput(true);
		bMovementBlocked = true;
	}
}

void ALangGameHUD::ExitMenuInputMode()
{
	if (IsMenuScreenOpen())
	{
		return; // Another screen is still showing (e.g. menu -> picker); keep menu input.
	}
	APlayerController* PC = GetOwningPlayerController();
	if (!PC)
	{
		return;
	}
	if (bMovementBlocked)
	{
		PC->SetIgnoreMoveInput(false);
		PC->SetIgnoreLookInput(false);
		bMovementBlocked = false;
	}
	PC->bShowMouseCursor = false;
	PC->SetInputMode(FInputModeGameOnly());
}

// ---------------------------------------------------------------------------
// Language picker
// ---------------------------------------------------------------------------

void ALangGameHUD::OpenLanguagePicker(bool bAllowCancel)
{
	APlayerController* PC = GetOwningPlayerController();
	if (!PC || !LanguageSelectWidgetClass || LanguageSelectInstance)
	{
		return;
	}

	LanguageSelectInstance = CreateWidget<ULanguageSelectWidget>(PC, LanguageSelectWidgetClass);
	if (!LanguageSelectInstance)
	{
		return;
	}

	TWeakObjectPtr<ALangGameHUD> WeakThis(this);
	LanguageSelectInstance->bAllowCancel = bAllowCancel; // Must be set before AddToViewport builds the layout.
	LanguageSelectInstance->OnLanguagePicked = [WeakThis](ELearningLanguage Language)
	{
		if (ALangGameHUD* Self = WeakThis.Get())
		{
			Self->HandleLanguagePicked(Language);
		}
	};
	LanguageSelectInstance->OnCancelled = [WeakThis]()
	{
		if (ALangGameHUD* Self = WeakThis.Get())
		{
			Self->CloseLanguagePicker();
		}
	};
	LanguageSelectInstance->AddToViewport(100);

	if (bAllowCancel)
	{
		EnterMenuInputMode();
	}
	else
	{
		EnterPickerInputMode(LanguageSelectInstance);
	}
}

void ALangGameHUD::HandleLanguagePicked(ELearningLanguage Language)
{
	// Switching language needs no other bookkeeping: quests from the old language are paused automatically
	// (UQuestSubsystem filters by language), and points/words are already kept per language.
	if (ULearnerSubsystem* Learner = GetGameInstance()->GetSubsystem<ULearnerSubsystem>())
	{
		Learner->SetLearningLanguage(Language);
	}
	CloseLanguagePicker();
	ContinueFirstStart(); // On a fresh start: the character picker next.
}

void ALangGameHUD::CloseLanguagePicker()
{
	if (LanguageSelectInstance)
	{
		LanguageSelectInstance->RemoveFromParent();
		LanguageSelectInstance = nullptr;
	}
	ExitMenuInputMode();
}

// ---------------------------------------------------------------------------
// Journal and menu
// ---------------------------------------------------------------------------

void ALangGameHUD::ToggleJournal()
{
	if (CharacterSelectInstance || LanguageSelectInstance)
	{
		return; // The picker has to be dealt with first.
	}
	if (JournalInstance)
	{
		CloseJournal();
		return;
	}

	APlayerController* PC = GetOwningPlayerController();
	if (!PC || !QuestJournalWidgetClass)
	{
		return;
	}
	if (bDialogueOpen)
	{
		CloseDialogue();
	}
	RemoveOtherScreens();

	JournalInstance = CreateWidget<UQuestJournalWidget>(PC, QuestJournalWidgetClass);
	if (!JournalInstance)
	{
		return;
	}
	TWeakObjectPtr<ALangGameHUD> WeakThis(this);
	JournalInstance->OnClose = [WeakThis]()
	{
		if (ALangGameHUD* Self = WeakThis.Get())
		{
			Self->CloseJournal();
		}
	};
	JournalInstance->AddToViewport(50);
	JournalInstance->Refresh(); // After AddToViewport, which is when the layout gets built.
	UGameSoundSubsystem::Play(this, ELangSound::MenuOpen);
	EnterMenuInputMode();
}

void ALangGameHUD::CloseJournal()
{
	if (JournalInstance)
	{
		JournalInstance->RemoveFromParent();
		JournalInstance = nullptr;
		UGameSoundSubsystem::Play(this, ELangSound::MenuBack);
	}
	ExitMenuInputMode();
}

void ALangGameHUD::ToggleMenu()
{
	if (CharacterSelectInstance || LanguageSelectInstance)
	{
		return;
	}
	if (MenuInstance)
	{
		CloseMenu();
		return;
	}

	APlayerController* PC = GetOwningPlayerController();
	if (!PC || !GameMenuWidgetClass)
	{
		return;
	}
	if (bDialogueOpen)
	{
		CloseDialogue();
	}
	RemoveOtherScreens();

	MenuInstance = CreateWidget<UGameMenuWidget>(PC, GameMenuWidgetClass);
	if (!MenuInstance)
	{
		return;
	}

	TWeakObjectPtr<ALangGameHUD> WeakThis(this);
	MenuInstance->OnResume = [WeakThis]()
	{
		if (ALangGameHUD* Self = WeakThis.Get()) Self->CloseMenu();
	};
	MenuInstance->OnOpenJournal = [WeakThis]()
	{
		if (ALangGameHUD* Self = WeakThis.Get()) Self->ToggleJournal(); // Closes the menu itself.
	};
	MenuInstance->OnOpenLibrary = [WeakThis]()
	{
		if (ALangGameHUD* Self = WeakThis.Get()) Self->OpenLibrary(); // Closes the menu itself.
	};
	MenuInstance->OnChangeLanguage = [WeakThis]()
	{
		ALangGameHUD* Self = WeakThis.Get();
		if (!Self) return;
		// Remove the menu without leaving menu input mode, then show the picker in its place.
		if (Self->MenuInstance)
		{
			Self->MenuInstance->RemoveFromParent();
			Self->MenuInstance = nullptr;
		}
		Self->OpenLanguagePicker(true);
	};
	MenuInstance->OnResetProgress = [WeakThis]()
	{
		ALangGameHUD* Self = WeakThis.Get();
		if (!Self) return;
		if (ULangSaveSubsystem* Save = Self->GetGameInstance()->GetSubsystem<ULangSaveSubsystem>())
		{
			// Reloads the level, which destroys this HUD; the new HUD shows the character and language pickers.
			Save->ResetProgress();
		}
	};
	MenuInstance->AddToViewport(60);
	UGameSoundSubsystem::Play(this, ELangSound::MenuOpen);
	EnterMenuInputMode();
}

void ALangGameHUD::CloseMenu()
{
	if (MenuInstance)
	{
		MenuInstance->RemoveFromParent();
		MenuInstance = nullptr;
		UGameSoundSubsystem::Play(this, ELangSound::MenuBack);
	}
	ExitMenuInputMode();
}

void ALangGameHUD::OpenLibrary(bool bOverDialogue)
{
	APlayerController* PC = GetOwningPlayerController();
	if (!PC || !WordLibraryWidgetClass || CharacterSelectInstance || LanguageSelectInstance)
	{
		return;
	}
	if (bDialogueOpen)
	{
		if (bOverDialogue && OllamaWidgetInstance)
		{
			// Pause, don't end: the NPC stays in conversation and the dialogue camera stays on.
			OllamaWidgetInstance->SetVisibility(ESlateVisibility::Collapsed);
			bLibraryOverDialogue = true;
		}
		else
		{
			CloseDialogue();
		}
	}
	RemoveOtherScreens();

	LibraryInstance = CreateWidget<UWordLibraryWidget>(PC, WordLibraryWidgetClass);
	if (!LibraryInstance)
	{
		return;
	}
	TWeakObjectPtr<ALangGameHUD> WeakThis(this);
	LibraryInstance->OnClose = [WeakThis]()
	{
		if (ALangGameHUD* Self = WeakThis.Get()) Self->CloseLibrary();
	};
	LibraryInstance->bOverDialogue = bOverDialogue; // Before ShowList: changes the Close button to "W  Back to conversation".
	LibraryInstance->AddToViewport(50);
	UGameSoundSubsystem::Play(this, ELangSound::MenuOpen);
	LibraryInstance->ShowList(); // After AddToViewport, which is when the layout gets built.
	if (bOverDialogue)
	{
		LibraryInstance->SetKeyboardFocus(); // So W reaches the library (it closes it).
	}
	EnterMenuInputMode();
}

void ALangGameHUD::CloseLibrary()
{
	if (LibraryInstance)
	{
		LibraryInstance->RemoveFromParent();
		LibraryInstance = nullptr;
		UGameSoundSubsystem::Play(this, ELangSound::MenuBack);
	}

	if (bLibraryOverDialogue && bDialogueOpen && OllamaWidgetInstance)
	{
		// Back to the paused conversation. Undo only the library's input block; the cursor and Game+UI
		// input mode are what the dialogue uses anyway, and the dialogue's own movement block stays.
		bLibraryOverDialogue = false;
		if (APlayerController* PC = GetOwningPlayerController(); PC && bMovementBlocked)
		{
			PC->SetIgnoreMoveInput(false);
			PC->SetIgnoreLookInput(false);
			bMovementBlocked = false;
		}
		OllamaWidgetInstance->SetVisibility(ESlateVisibility::Visible);
		OllamaWidgetInstance->ResumeConversation();
		return;
	}
	bLibraryOverDialogue = false;
	ExitMenuInputMode();
}

void ALangGameHUD::RemoveOtherScreens()
{
	// Only one of journal / menu / library is shown at a time. Removing them here (rather than via their
	// Close functions) keeps menu input mode on, since another screen is about to open.
	if (JournalInstance)
	{
		JournalInstance->RemoveFromParent();
		JournalInstance = nullptr;
	}
	if (MenuInstance)
	{
		MenuInstance->RemoveFromParent();
		MenuInstance = nullptr;
	}
	if (LibraryInstance)
	{
		LibraryInstance->RemoveFromParent();
		LibraryInstance = nullptr;
	}
}

// ---------------------------------------------------------------------------
// Dialogue
// ---------------------------------------------------------------------------

void ALangGameHUD::HandleInteract(AActor* Target)
{
	if (IsMenuScreenOpen())
	{
		return; // Interact (E) does nothing while the picker, journal or menu is open.
	}
	if (bDialogueOpen)
	{
		UGameSoundSubsystem::Play(this, ELangSound::MenuBack); // E ends the conversation
		CloseDialogue();
	}
	else if (Target != nullptr)
	{
		OpenDialogue(Target);
	}
}

void ALangGameHUD::OpenDialogue(AActor* Target)
{
	ACharacter_NPC* NPC = Cast<ACharacter_NPC>(Target);
	if (!OllamaWidgetInstance || !NPC)
	{
		return;
	}

	bDialogueOpen = true;
	CurrentNPC = NPC;
	UGameSoundSubsystem::Play(this, ELangSound::TalkStart);
	NPC->BeginConversation(GetOwningPawn()); // Faces the player and waves.
	if (ACharacter_Player* Player = Cast<ACharacter_Player>(GetOwningPawn()))
	{
		Player->BeginConversation(NPC); // Faces the NPC and waves back.
	}

	OllamaWidgetInstance->SetVisibility(ESlateVisibility::Visible);
	OllamaWidgetInstance->BeginConversation(NPC);

	if (APlayerController* PC = GetOwningPlayerController())
	{
		PC->bShowMouseCursor = true;
		// Game+UI so the widget can receive text input while the game stays ticking.
		PC->SetInputMode(FInputModeGameAndUI());

		// The player stays put while talking, so the framing of the dialogue camera holds.
		if (bUseDialogueCamera && !bDialogueInputBlocked)
		{
			PC->SetIgnoreMoveInput(true);
			PC->SetIgnoreLookInput(true);
			bDialogueInputBlocked = true;
		}
	}
	StartDialogueCamera(NPC);
}

void ALangGameHUD::CelebrateQuest(int32 Coins)
{
	if (!bDialogueOpen || !OllamaWidgetInstance || CelebrationSeconds <= 0.f)
	{
		CloseDialogue();
		return;
	}

	OllamaWidgetInstance->SetVisibility(ESlateVisibility::Collapsed);
	UWidgetBlueprintLibrary::SetFocusToGameViewport(); // So E still reaches the player and can skip this.

	if (EffectsInstance)
	{
		EffectsInstance->Celebrate(Coins > 0 ? FString::Printf(TEXT("Quest complete!  +%d coins"), Coins) : FString(TEXT("Quest complete!")), CelebrationSeconds);
	}
	if (ACharacter_Player* Player = Cast<ACharacter_Player>(GetOwningPawn()))
	{
		Player->GetCharacterAnimation()->PlayEmote(ECharacterEmote::Overjoyed);
	}
	if (ACharacter_NPC* NPC = CurrentNPC.Get(); NPC && NPC->CharacterAnimation)
	{
		NPC->CharacterAnimation->PlayEmote(ECharacterEmote::Clap);
	}
	GetWorldTimerManager().SetTimer(CelebrationTimer, this, &ALangGameHUD::CloseDialogue, CelebrationSeconds, false);
}

void ALangGameHUD::CloseDialogue()
{
	GetWorldTimerManager().ClearTimer(CelebrationTimer);
	if (!OllamaWidgetInstance)
	{
		return;
	}

	bDialogueOpen = false;
	bLibraryOverDialogue = false; // e.g. J or M pressed while the library was open over the conversation.
	if (ACharacter_NPC* NPC = CurrentNPC.Get())
	{
		NPC->EndConversation();
	}
	CurrentNPC.Reset();

	OllamaWidgetInstance->EndConversation();
	OllamaWidgetInstance->SetVisibility(ESlateVisibility::Collapsed);

	StopDialogueCamera();

	if (APlayerController* PC = GetOwningPlayerController())
	{
		if (bDialogueInputBlocked)
		{
			PC->SetIgnoreMoveInput(false);
			PC->SetIgnoreLookInput(false);
			bDialogueInputBlocked = false;
		}
		PC->bShowMouseCursor = false;
		PC->SetInputMode(FInputModeGameOnly());
	}
}

void ALangGameHUD::StartDialogueCamera(ACharacter_NPC* NPC)
{
	ACharacter_Player* Player = Cast<ACharacter_Player>(GetOwningPawn());
	if (!bUseDialogueCamera || !Player || !NPC)
	{
		return;
	}

	FVector PlayerLoc = Player->GetActorLocation();
	const FVector NpcLoc = NPC->GetActorLocation();

	// Flat direction from the player to the NPC. Falls back to the player's facing if they overlap.
	FVector Forward = NpcLoc - PlayerLoc;
	Forward.Z = 0.f;
	if (!Forward.Normalize())
	{
		Forward = Player->GetActorForwardVector();
	}

	// Face each other. (The NPC already turned to the player in ACharacter_NPC::BeginConversation.)
	Player->SetActorRotation(FRotator(0.f, Forward.Rotation().Yaw, 0.f));

	// Too close and the player's head covers the NPC from any angle: step back first (swept, so never into a wall;
	// a blocked step just stops short).
	if (FVector::Dist2D(PlayerLoc, NpcLoc) < DialogueStandDistance)
	{
		FVector StepTo = NpcLoc - Forward * DialogueStandDistance;
		StepTo.Z = PlayerLoc.Z;
		Player->SetActorLocation(StepTo, true);
		PlayerLoc = Player->GetActorLocation();
	}

	Player->BeginDialogueView(FMath::Lerp(PlayerLoc, NpcLoc, DialogueFocusOnNpc), DialogueFovScale);
}

void ALangGameHUD::StopDialogueCamera()
{
	if (ACharacter_Player* Player = Cast<ACharacter_Player>(GetOwningPawn()))
	{
		Player->EndDialogueView();
	}
}

// ---------------------------------------------------------------------------
// Overlay
// ---------------------------------------------------------------------------

// Called every frame by the engine. Shows the overlay widget (UHUDOverlayWidget) while exploring and hides it
// while a menu screen or the dialogue panel is open, so the conversation shot stays clean.
void ALangGameHUD::DrawHUD()
{
	Super::DrawHUD();

	const ULearnerSubsystem* Learner = GetGameInstance()->GetSubsystem<ULearnerSubsystem>();
	const bool bShow = bDrawProgressOverlay && Learner && Learner->HasChosenLanguage() && !IsMenuScreenOpen() && !bDialogueOpen;

	if (bShow && !OverlayInstance)
	{
		if (APlayerController* PC = GetOwningPlayerController())
		{
			OverlayInstance = CreateWidget<UHUDOverlayWidget>(PC, UHUDOverlayWidget::StaticClass());
			OverlayInstance->AddToViewport(10);
		}
	}
	if (OverlayInstance)
	{
		const ESlateVisibility Wanted = bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
		if (OverlayInstance->GetVisibility() != Wanted)
		{
			OverlayInstance->SetVisibility(Wanted);
			if (bShow)
			{
				OverlayInstance->Refresh();
			}
		}
	}
}
