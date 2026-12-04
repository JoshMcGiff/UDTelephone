/*
 * WordLibraryWidget
 *
 * The word library, opened from the menu. Browse every word in the word bank for the current learning
 * language, look up its details, and train on it.
 *
 * Views (only one shows at a time; each rebuilds the Toolbar / Body / Footer areas):
 *   List     — all words, filterable (All / Used by me / Heard / Not mastered), with a side panel for the selected
 *              word: translation, grammar, mastery, history, "Look up" (fetches info from the API) and "Train this
 *              word". Clicking another card just moves the selection; the grid stays where it was.
 *   Question — one training question in the chosen mode.
 *   Summary  — end of a training session: score, words mastered, coins earned.
 *
 * Training modes (sessions of TrainingSessionLength words, weakest words first):
 *   Multiple choice — see the word, pick its English translation from up to 4.
 *   Typed recall    — see the translation, type the word. Missing accents count as right, with a note.
 *   Flashcards      — see the word, reveal the answer, mark "I knew it" / "I didn't". Self-graded, so it
 *                     can only raise mastery up to FlashcardMasteryCap.
 * Only words with a translation (from the API's /words/info) can be trained. "Look up missing" fetches
 * translations for words that don't have one yet.
 *
 * Builds its own layout in C++ (no Widget Blueprint needed).
 */
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/SlateEnums.h"
#include "LanguageTypes.h"
#include "LearnerSubsystem.h"
#include "WordLibraryWidget.generated.h"

class UVerticalBox;
class UWrapBox;
class UTextBlock;
class UScrollBox;
class UEditableTextBox;
class UPanelWidget;
class ULangTextButton;

UCLASS()
class LANGGAME_API UWordLibraryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Called when the player presses Close. */
	TFunction<void()> OnClose;

	/** Shows the word list (call after adding to the viewport). */
	void ShowList();

	/**
	 * Opened with W from a conversation (set by the HUD before ShowList): Close reads "W  Back to conversation",
	 * and W closes the library, except while typing an answer.
	 */
	bool bOverDialogue = false;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	enum class EFilter : uint8 { All, Used, Heard, NotMastered };
	enum class ETrainingMode : uint8 { MultipleChoice, TypedRecall, Flashcards };

	/** One word in a training session. */
	struct FTrainingItem
	{
		FWordBankEntry Entry;
		FWordInfo Info;
	};

	// ── Views ───────────────────────────────────────────────────────────────
	void BuildLayout();
	/** Rebuilds the list but keeps the grid's scroll position (used when only the selection or a word's info changed). */
	void RefreshList();
	/** Fills the side panel for SelectedWord. */
	void FillSidePanel();
	/** Starts a session. With OnlyWord set, the session is just that word. */
	void StartTraining(ETrainingMode Mode, const FString& OnlyWord = FString());
	void ShowQuestion();
	void ShowSummary();
	/** Clears the toolbar, body and footer, sets the title, and scrolls to the top. */
	void ResetView(const FString& Title);

	// ── Training actions ────────────────────────────────────────────────────
	void AnswerMultipleChoice(const FString& Chosen);
	void AnswerTyped();
	void AnswerFlashcard(bool bKnewIt);
	/** Records the answer for the current word and builds the feedback text. */
	void RecordAnswer(bool bCorrect, bool bSelfGraded, const FString& Feedback);
	void NextQuestion();

	UFUNCTION()
	void OnTypedCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	// ── Word info ───────────────────────────────────────────────────────────
	/** Looks up words without a translation, one request at a time (at most 10 per click). */
	void LookUpMissing();
	void LookUpNext(TArray<FString> Queue, int32 Done, int32 Total);

	// ── Helpers ─────────────────────────────────────────────────────────────
	ULearnerSubsystem* GetLearner() const;
	ELearningLanguage GetLanguage() const;
	/** Words in the current language that have a cached translation (i.e. can be trained). */
	TArray<FTrainingItem> GetTrainableWords() const;
	bool PassesFilter(const FWordBankEntry& Entry) const;

	UTextBlock* AddText(UPanelWidget* Parent, const FString& Text, int32 FontSize, const FLinearColor& Color, float TopPadding = 0.f);
	ULangTextButton* AddButton(UPanelWidget* Parent, const FString& Label, TFunction<void()> OnClick, bool bFlat = false, int32 FontSize = 16);
	/** Runs Fn on the next tick. Used for every view change triggered by a button inside the view being replaced. */
	void NextTick(TFunction<void()> Fn);

	static FString MasteryText(int32 Mastery);
	/** Lower-case, no surrounding punctuation, and accents removed (á -> a, ñ -> n, ß -> ss). */
	static FString StripAccents(const FString& Text);

	// ── Layout ──────────────────────────────────────────────────────────────
	UPROPERTY() TObjectPtr<UTextBlock> Title;
	UPROPERTY() TObjectPtr<UTextBlock> Summary;
	UPROPERTY() TObjectPtr<UWrapBox> Toolbar;
	UPROPERTY() TObjectPtr<UScrollBox> Scroll;
	UPROPERTY() TObjectPtr<UVerticalBox> Body;
	/** Right of the grid; shown only in the list view. */
	UPROPERTY() TObjectPtr<UWidget> SidePanelFrame;
	UPROPERTY() TObjectPtr<UVerticalBox> SidePanel;
	UPROPERTY() TObjectPtr<UWrapBox> Footer;
	/** The answer box in typed-recall questions. */
	UPROPERTY() TObjectPtr<UEditableTextBox> AnswerBox;

	// ── State ───────────────────────────────────────────────────────────────
	EFilter Filter = EFilter::All;
	/** The word shown in the side panel (kept across views, so "Back to library" returns to it). */
	FString SelectedWord;
	/** Set when "Train this word" started the session, so "Train again" repeats that word. */
	FString TrainingWord;
	ETrainingMode Mode = ETrainingMode::MultipleChoice;
	TArray<FTrainingItem> Session;
	int32 SessionIndex = 0;
	int32 SessionCorrect = 0;
	int32 SessionMastered = 0;
	int32 SessionCoins = 0;
	/** Multiple-choice options for the current question (shuffled once, so they don't move on redraw). */
	TArray<FString> Options;
	bool bAnswered = false;
	bool bRevealed = false;
	FString Feedback;
	FLinearColor FeedbackColor = FLinearColor::White;
	/** Status line for "Look up missing" progress, shown in the list view. */
	FString LookupStatus;
	bool bLookupRunning = false;
};
