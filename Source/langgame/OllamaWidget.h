// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "LanguageTypes.h"
#include "OllamaWidget.generated.h"

class ACharacter_NPC;
class UWrapBox;
class UScrollBox;
class ULangTextButton;
struct FPlayerMessageOutcome;
struct FWordInfo;

/**
 * Dialogue panel. (Name kept so BP_OllamaWidget stays parented correctly.)
 *
 * Two ways to get a layout:
 *   - Built in C++ (the default; ALangGameHUD::bUseBuiltInDialogueLayout). Used when the class has no designed
 *     layout: BuildLayout() creates every widget below. It sits centred along the bottom of the screen, about
 *     half its width (the dialogue camera frames both characters above it):
 *         ( feedback / word info )      card, hidden when empty
 *         [Points]                      tab
 *         ( NPC name | the NPC's line ) speech box; words coloured by part of speech; switches to the chat log
 *         [W - Bank]   [X - Chat history]  tabs
 *         ( input box          [Send] )
 *                                  [E - Exit]  bottom-right corner of the screen
 *   - Designed in a Widget Blueprint (BP_OllamaWidget). Widgets are connected to the pointers below *by name*,
 *     so the names in the Blueprint's Hierarchy panel must match. PromptInput, ResponseText and SubmitButton
 *     are needed for a working panel; the rest are optional.
 *
 * Flow: the HUD shows this panel and calls BeginConversation(NPC) -> the NPC's opening line appears.
 * The player types and presses Enter/Submit -> UDialogueSubsystem runs the turn -> the reply and the
 * grammar feedback appear. Tapping a word in the reply awards points and shows its info.
 *
 * Keys: while the input box has focus, every key types. Otherwise W opens the word bank, X toggles the chat log,
 * Enter starts typing, and E (handled by the player character) ends the conversation. Enter on an empty
 * input box, or after sending, leaves the box so the keys work again.
 */
UCLASS()
class LANGGAME_API UOllamaWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UOllamaWidget(const FObjectInitializer& ObjectInitializer);

	/** Start talking to an NPC: shows their name and requests their opening line. */
	void BeginConversation(ACharacter_NPC* NPC);

	void EndConversation();

	/** Called when the panel is shown again after the word library was opened over it (W). */
	void ResumeConversation();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UEditableTextBox* PromptInput;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* ResponseText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UButton* SubmitButton;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* SpeakerNameText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UWrapBox* ResponseWords;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* FeedbackText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* WordInfoText;

	/**
	 * Optional ScrollBox named ChatHistory: the conversation so far, one text block per line
	 * ("You: ..." / "<NPC name>: ..."). Cleared when a new conversation starts; scrolls to the newest line.
	 */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UScrollBox* ChatHistory;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Chat History", meta = (ClampMin = "8"))
	int32 ChatFontSize = 14;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Chat History")
	FLinearColor PlayerChatColor = FLinearColor(0.7f, 0.9f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Chat History")
	FLinearColor NpcChatColor = FLinearColor(0.9f, 0.9f, 0.9f);

	/** Font size for the tappable words in ResponseWords. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue", meta = (ClampMin = "8"))
	int32 WordFontSize = 18;

	/**
	 * Colour of a tappable word by part of speech, keyed by the API's "pos" names (noun, verb, adjective,
	 * adverb, pronoun, preposition, ...). Words with an unknown or unlisted part of speech use WordColor.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Words")
	TMap<FString, FLinearColor> PartOfSpeechColors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Words")
	FLinearColor WordColor = FLinearColor(0.24f, 0.17f, 0.11f);

	/**
	 * Grammatical gender colours ("masculine", "feminine", "neuter"). Nouns sit on a rounded highlight of their
	 * gender's colour (lightened), and adjectives are written in the gender of the noun they describe, so agreement
	 * is visible at a glance. Nouns without a gender (e.g. English) use NounHighlight.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Words")
	TMap<FString, FLinearColor> GenderColors;

	/** Highlight behind nouns with no gender. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Words")
	FLinearColor NounHighlight = FLinearColor(FColor(0xEC, 0xE1, 0xC8));

	/** Highlight behind the word under the mouse (tappable words only). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Words")
	FLinearColor WordHoverColor = FLinearColor(FColor(0xFD, 0xD8, 0x5C));

	/**
	 * Hiding the wait for the API: the NPC first "thinks" (Thinking animation + animated dots) for at least this
	 * long, even if the line is already there, so it reads as the NPC coming up with it. Opening line / replies.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Waiting", meta = (ClampMin = "0"))
	float OpeningThinkSeconds = 1.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Waiting", meta = (ClampMin = "0"))
	float ReplyThinkSeconds = 0.8f;
	/**
	 * If the real line still isn't ready after the think time, the NPC says a short template line in its language
	 * ("Oh, hello there...", "Hmm, let me think...") that the player clicks / presses Space to continue past,
	 * which buys more time. After that the NPC thinks (animation + dots) until the line arrives.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Waiting")
	bool bUseTemplateLines = true;

	/** Seconds between words appearing as the NPC "speaks". 0 shows the whole line at once. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue|Words", meta = (ClampMin = "0"))
	float WordRevealInterval = 0.06f;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue")
	TObjectPtr<ACharacter_NPC> ConversationPartner;

private:
	/** Creates the C++ layout (see the class comment). Only runs when there's no designed layout. */
	void BuildLayout();
	/** Shows the NPC's line or the chat log in the speech box. */
	void SetShowingHistory(bool bShow);
	/** Typing in the input box, or using the panel's hotkeys. */
	void FocusInput();
	void FocusPanel();
	void OpenWordBank();
	/** After a quest is handed in: swaps the input row for the "Finish quest" button (or back). */
	void ShowFinishQuest(bool bShow);
	/** The "Finish quest" button: celebrates, then closes the conversation (ALangGameHUD::CelebrateQuest). */
	void FinishQuest();
	bool bFinishQuestShown = false;
	UPROPERTY() TObjectPtr<UWidget> InputArea;
	UPROPERTY() TObjectPtr<ULangTextButton> FinishQuestButton;
	/** Where tapped words fly to. */
	UPROPERTY() TObjectPtr<ULangTextButton> BankTabButton;
	/** Seconds left of the bank tab's "word received" bounce. */
	float BankPulse = 0.f;
	/** Coins paid for the quest just handed in, for the celebration banner. */
	int32 FinishedQuestCoins = 0;
	/** Sparkles from a newly learned word to the bank tab. */
	void SendWordToBank(const UWidget* From, const FString& Word);
	/** Hides the feedback card when it has nothing to show. */
	void RefreshFeedbackCard();
	/** How a word of the NPC's line is drawn: text colour, and a rounded highlight behind it (nouns). */
	struct FWordLook {
		FLinearColor Text;
		bool bHighlight = false;
		FLinearColor Highlight = FLinearColor::Transparent;
	};
	FWordLook LookForWord(const FString& Word) const;
	/** Part of speech and gender of a word in the current NPC line (from the API, or a past word lookup). */
	void FindWordGrammar(const FString& Word, FString& OutPos, FString& OutGender) const;

	// Created by BuildLayout (null with a designed layout).
	UPROPERTY() TObjectPtr<class UWidgetSwitcher> SpeechSwitcher;
	UPROPERTY() TObjectPtr<UWidget> FeedbackCard;
	UPROPERTY() TObjectPtr<UTextBlock> PointsText;
	UPROPERTY() TObjectPtr<UTextBlock> HistoryTabText;
	/** "Click or press Space to continue", under a template line. */
	UPROPERTY() TObjectPtr<UTextBlock> ContinueHint;

	/**
	 * Waiting for an NPC line:
	 *   Pause    - NPC thinking (animation + dots), at least Opening/ReplyThinkSeconds.
	 *   Template - NPC says a template line; waits for the player to continue.
	 *   Thinking - continued, line still not ready: NPC thinking until it arrives.
	 * The real line is shown when it has arrived AND the pause is over AND (if a template was shown) the player continued.
	 */
	enum class ENpcWait : uint8 { None, Pause, Template, Thinking };
	ENpcWait WaitState = ENpcWait::None;
	float WaitTimer = 0.f;
	float WaitPauseSeconds = 0.f;
	float DotsTimer = 0.f;
	int32 DotsCount = 0;
	bool bWaitOpening = false;
	/** Shows the real line (and its feedback) once it's allowed to appear. */
	TFunction<void()> PendingNpcLine;

	void BeginNpcWait(bool bOpening);
	/** The real line has arrived: shows it now, or as soon as the wait allows. */
	void DeliverNpcLine(TFunction<void()> Show);
	/** Player clicked / pressed Space on a template line. */
	void AdvanceTemplate();
	void FinishNpcWait();
	/** Ends any wait without showing a line (conversation closed). */
	void CancelNpcWait();
	void SetWaitText(const FString& Text, bool bShowContinue);

	/** Children of ResponseWords still hidden by the word-by-word reveal, in order. */
	TArray<TWeakObjectPtr<UWidget>> PendingReveal;
	float RevealTimer = 0.f;
	int32 ShownPoints = -1;
	bool bShowingHistory = false;

	void SubmitPrompt();
	/** bFiller: a waiting line (ULanguageLibrary::GetFillerLine): tappable words too, but not counted as words the NPC used. */
	void ShowNpcLine(const FString& Line, bool bFiller = false);
	/** Locks / unlocks sending, and clears the speech bubble while busy (BeginNpcWait then fills it). */
	void SetBusy(bool bInBusy);
	void SetFeedback(const FString& Text);
	void SetWordInfo(const FString& Text);
	/** Appends one line to ChatHistory (if present) and scrolls to it. */
	void AppendChatLine(bool bFromPlayer, const FString& Text);
	void HandleWordTapped(ULangTextButton* Button);

	static FString DescribeOutcome(const FString& PlayerText, const FPlayerMessageOutcome& Outcome);
	/** Which word-bank word a displayed chunk stands for, given the API's tokenization of the line (if any). */
	static FString MatchChunkToWord(const FString& NormalizedChunk, const TArray<FString>& ApiWords);
	static FString DescribeWordInfo(const FWordInfo& Info);

	UFUNCTION()
	void OnSubmitClicked();

	UFUNCTION()
	void OnPromptCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	/** Bumped on every Begin/EndConversation so late API replies for an old conversation are ignored. */
	int32 ConversationSerial = 0;
	bool bBusy = false;
	FString CurrentLine;

	/** Words whose info is being fetched for the current line (GetLineWordsInfo); a tap on one waits for that instead of asking again. */
	TSet<FString> PendingWordInfo;
	/** A word tapped while its info was still on the way: shown when it arrives. */
	FString TappedPendingWord;
	/** Looks up every word of a line that isn't cached yet, in one request, as soon as the line is shown. */
	void PrefetchWordInfo(const TArray<FString>& Words, ELearningLanguage Language, const FString& Line);
	/** Asks the API for one word's info and shows it (a tap on a word nobody has looked up yet). */
	void LookUpWord(const FString& Word, ELearningLanguage Language);
	/** Shows a word's info in the info line (or that it isn't a real word). */
	void ShowWordInfoResult(const FString& Word, ELearningLanguage Language, bool bSucceeded, const FWordInfo& Info);
	/** The quest the current NPC line is about (INDEX_NONE if none). Points from tapping its words are credited there. */
	int32 CurrentQuestId = INDEX_NONE;
};
