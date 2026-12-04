/*
 * GameMenuWidget
 *
 * The in-game menu, opened with M. Buttons:
 *   Change language  -> opens the language picker (with Cancel)
 *   Quest journal    -> opens the journal
 *   Word library     -> browse the word bank and train on it
 *   Reset progress   -> deletes the save and restarts (click twice to confirm)
 *   Resume           -> closes the menu
 *
 * The widget only reports which button was pressed; ALangGameHUD decides what each one does.
 * Builds its own layout in C++ (no Widget Blueprint needed).
 */
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameMenuWidget.generated.h"

class ULangTextButton;

UCLASS(Config = Game)
class LANGGAME_API UGameMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** The paper's title, shown with the authors at the bottom of the menu. Set in DefaultGame.ini: [/Script/langgame.GameMenuWidget] PaperTitle=... */
	UPROPERTY(Config, EditAnywhere, Category = "Menu")
	FString PaperTitle;

	TFunction<void()> OnChangeLanguage;
	TFunction<void()> OnOpenJournal;
	TFunction<void()> OnOpenLibrary;
	TFunction<void()> OnResetProgress;
	TFunction<void()> OnResume;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildLayout();
	/** bPrimary: the green main action. KeyHint: the key that does the same thing (shown on the right), or empty. */
	ULangTextButton* AddButton(class UVerticalBox* Column, const FString& Label, const FString& KeyHint, bool bPrimary, TFunction<void()> OnClick);
	void HandleReset();

	/** Kept so its label can change to the confirmation text. */
	UPROPERTY()
	TObjectPtr<ULangTextButton> ResetButton;

	/** Reset needs two clicks; the first only arms it. */
	bool bResetArmed = false;
};
