// Copyright Epic Games, Inc. All Rights Reserved.

/*
 * OllamaWidget implementation (the dialogue panel). See OllamaWidget.h for the overview.
 *
 * Two safety mechanisms appear throughout:
 *   - bBusy:              while waiting for the API, Submit is disabled so the player can't send twice.
 *   - ConversationSerial: a counter bumped every time a conversation opens or closes. Each async request
 *                         remembers the value it started with; if it doesn't match when the reply arrives,
 *                         the player has moved on, and the reply is dropped instead of appearing in the
 *                         wrong conversation.
 */
#include "OllamaWidget.h"
#include "GameSoundSubsystem.h"
#include "Character_NPC.h"
#include "CharacterAnimComponent.h"
#include "DialogueSubsystem.h"
#include "LangApiSubsystem.h"
#include "LearnerSubsystem.h"
#include "QuestSubsystem.h"
#include "LangTextButton.h"
#include "LangUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "LangGameHUD.h"
#include "LangGameSettings.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

// ---------------------------------------------------------------------------
// Look of the built-in layout: a cosy, rounded style (cream speech box, coloured tabs).
// ---------------------------------------------------------------------------

// The shared look (LangUIStyle.h); the old local name is kept for the layout code below.
namespace DialogueStyle = LangUI;

UOllamaWidget::UOllamaWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Readable on the cream speech box. Keys match the "pos" names the API sends (Universal Dependencies tags,
	// named in api_forms.py: noun, verb, adjective, adverb, pronoun, preposition, determiner, ...).
	PartOfSpeechColors.Add(TEXT("noun"),         LangUI::Ink);                        // + a rounded highlight (gender)
	PartOfSpeechColors.Add(TEXT("verb"),         FLinearColor(FColor(0xD0, 0x2B, 0x1F))); // red
	PartOfSpeechColors.Add(TEXT("verbal noun"),  FLinearColor(FColor(0xD0, 0x2B, 0x1F)));
	PartOfSpeechColors.Add(TEXT("copula"),       FLinearColor(FColor(0xD0, 0x2B, 0x1F)));
	PartOfSpeechColors.Add(TEXT("adjective"),    FLinearColor(FColor(0x1E, 0x8C, 0x3A))); // green (gender colour when known)
	PartOfSpeechColors.Add(TEXT("adverb"),       FLinearColor(FColor(0x8A, 0x3F, 0xB8))); // purple
	PartOfSpeechColors.Add(TEXT("pronoun"),      FLinearColor(FColor(0x00, 0x86, 0x8F))); // teal
	PartOfSpeechColors.Add(TEXT("preposition"),  FLinearColor(FColor(0xD9, 0x7A, 0x00))); // orange
	PartOfSpeechColors.Add(TEXT("determiner"),   FLinearColor(FColor(0x8A, 0x6A, 0x44))); // soft brown
	PartOfSpeechColors.Add(TEXT("conjunction"),  FLinearColor(FColor(0x6B, 0x7A, 0x8F))); // slate
	PartOfSpeechColors.Add(TEXT("particle"),     FLinearColor(FColor(0x6B, 0x7A, 0x8F)));
	PartOfSpeechColors.Add(TEXT("interjection"), FLinearColor(FColor(0xC2, 0x4E, 0x8A)));

	GenderColors.Add(TEXT("masculine"), FLinearColor(FColor(0x1F, 0x63, 0xC6))); // blue
	GenderColors.Add(TEXT("feminine"),  FLinearColor(FColor(0xC0, 0x30, 0x7A))); // magenta
	GenderColors.Add(TEXT("neuter"),    FLinearColor(FColor(0x9A, 0x6A, 0x00))); // amber
}

TSharedRef<SWidget> UOllamaWidget::RebuildWidget()
{
	// A designed layout (BP_OllamaWidget) already has a root; the plain C++ class builds its own.
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	return Super::RebuildWidget();
}

void UOllamaWidget::BuildLayout()
{
	using namespace DialogueStyle;

	// Colours for dark text on the light boxes (the property defaults suit a dark background).
	PlayerChatColor = FLinearColor(0.10f, 0.36f, 0.78f);
	NpcChatColor = Ink;
	WordColor = Ink;
	WordFontSize = 20;
	ChatFontSize = 16;

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	WidgetTree->RootWidget = Root;

	// The panel sits centred along the bottom, about half the screen wide; the dialogue camera frames both
	// characters in the space above it (see ALangGameHUD::StartDialogueCamera).
	UHorizontalBox* Thirds = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UOverlaySlot* S = Root->AddChildToOverlay(Thirds))
	{
		S->SetHorizontalAlignment(HAlign_Fill);
		S->SetVerticalAlignment(VAlign_Bottom);
	}
	auto AddSideSpace = [this, Thirds]()
	{
		USpacer* Side = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass());
		Thirds->AddChildToHorizontalBox(Side)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	};
	AddSideSpace();

	USizeBox* ColumnSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	if (UHorizontalBoxSlot* S = Thirds->AddChildToHorizontalBox(ColumnSize))
	{
		FSlateChildSize Ratio(ESlateSizeRule::Fill);
		Ratio.Value = 2.2f; // Side spaces 1 : panel 2.2 : 1, about 52% of the width.
		S->SetSize(Ratio);
		S->SetVerticalAlignment(VAlign_Bottom);
		S->SetPadding(FMargin(0.f, 0.f, 0.f, 28.f));
	}
	AddSideSpace();

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	ColumnSize->SetContent(Column);

	// ── Feedback card: grammar results, points, tapped-word info (above the panel; hidden when empty) ──
	UBorder* CardBox = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	CardBox->SetBrush(Rounded(DialogueStyle::Card, FVector4(14.f, 14.f, 14.f, 14.f), GoldEdge, 2.f));
	CardBox->SetPadding(FMargin(16.f, 8.f));
	UVerticalBox* CardLines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	CardBox->SetContent(CardLines);
	FeedbackText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	WordInfoText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	for (UTextBlock* Text : { FeedbackText, WordInfoText })
	{
		Text->SetColorAndOpacity(FSlateColor(Ink));
		Text->SetAutoWrapText(true);
		SetFont(Text, 14);
		CardLines->AddChildToVerticalBox(Text);
	}
	FeedbackCard = CardBox;
	if (UVerticalBoxSlot* S = Column->AddChildToVerticalBox(CardBox))
	{
		S->SetPadding(FMargin(12.f, 0.f, 12.f, 10.f));
	}

	// ── Points tab ──
	UBorder* PointsBox = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	PointsBox->SetBrush(Rounded(PointsTab, FVector4(12.f, 12.f, 0.f, 0.f)));
	PointsBox->SetPadding(FMargin(16.f, 5.f));
	PointsText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	PointsText->SetColorAndOpacity(FSlateColor(Ink));
	SetFont(PointsText, 16, true);
	PointsBox->SetContent(PointsText);
	if (UVerticalBoxSlot* S = Column->AddChildToVerticalBox(PointsBox))
	{
		S->SetHorizontalAlignment(HAlign_Left);
		S->SetPadding(FMargin(28.f, 0.f, 0.f, 0.f));
	}

	// ── Speech box: name tag + the NPC's line, or the chat log ──
	USizeBox* SpeechSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	SpeechSize->SetMinDesiredHeight(160.f);
	SpeechSize->SetMaxDesiredHeight(260.f);
	Column->AddChildToVerticalBox(SpeechSize);

	UBorder* Speech = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Speech->SetBrush(Rounded(Cream, FVector4(28.f, 28.f, 28.f, 28.f), CreamEdge, 3.f));
	Speech->SetPadding(FMargin(24.f, 20.f));
	SpeechSize->SetContent(Speech);

	SpeechSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass());
	Speech->SetContent(SpeechSwitcher);

	UHorizontalBox* LineRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	SpeechSwitcher->AddChild(LineRow);

	UBorder* Tag = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Tag->SetBrush(Rounded(NameTag, FVector4(14.f, 14.f, 14.f, 14.f)));
	Tag->SetPadding(FMargin(14.f, 4.f));
	SpeakerNameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	SpeakerNameText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	SetFont(SpeakerNameText, 18, true);
	Tag->SetContent(SpeakerNameText);
	if (UHorizontalBoxSlot* S = LineRow->AddChildToHorizontalBox(Tag))
	{
		S->SetVerticalAlignment(VAlign_Top);
		S->SetPadding(FMargin(0.f, 0.f, 14.f, 0.f));
	}

	UVerticalBox* LineColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LineRow->AddChildToHorizontalBox(LineColumn)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ResponseText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	ResponseText->SetColorAndOpacity(FSlateColor(Ink));
	ResponseText->SetAutoWrapText(true);
	SetFont(ResponseText, WordFontSize);
	LineColumn->AddChildToVerticalBox(ResponseText);
	ResponseWords = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
	LineColumn->AddChildToVerticalBox(ResponseWords);
	ContinueHint = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	ContinueHint->SetText(FText::FromString(TEXT("Click or press Space to continue")));
	ContinueHint->SetColorAndOpacity(FSlateColor(Ink.CopyWithNewOpacity(0.55f)));
	SetFont(ContinueHint, 13, true);
	ContinueHint->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* HintSlot = LineColumn->AddChildToVerticalBox(ContinueHint))
	{
		HintSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	}

	ChatHistory = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	SpeechSwitcher->AddChild(ChatHistory);

	// ── Tabs: W - Bank (left), X - Chat history (right), sitting on top of the input box ──
	UHorizontalBox* Tabs = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* S = Column->AddChildToVerticalBox(Tabs))
	{
		S->SetPadding(FMargin(28.f, 14.f, 28.f, 0.f));
	}
	TWeakObjectPtr<UOllamaWidget> WeakThis(this);
	auto MakeTab = [this](const FString& Label)
	{
		ULangTextButton* TabButton = WidgetTree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
		TabButton->Setup(WidgetTree, Label, Label, 15);
		TabButton->SetStyle(DialogueStyle::Button(DialogueStyle::Tab, FVector4(12.f, 12.f, 0.f, 0.f)));
		TabButton->SetFocusable(false); // Keyboard focus stays on the panel / input box.
		if (UTextBlock* L = TabButton->GetLabel())
		{
			L->SetColorAndOpacity(FSlateColor(DialogueStyle::Ink));
			DialogueStyle::SetFont(L, 15, true);
		}
		return TabButton;
	};
	ULangTextButton* BankTab = MakeTab(TEXT("W - Bank"));
	BankTab->SetRenderTransformPivot(FVector2D(0.5f, 1.f)); // Bounces up from the input box.
	BankTabButton = BankTab;
	BankTab->OnTapped = [WeakThis](ULangTextButton*) { if (UOllamaWidget* Self = WeakThis.Get()) Self->OpenWordBank(); };
	Tabs->AddChildToHorizontalBox(BankTab)->SetVerticalAlignment(VAlign_Bottom);
	Tabs->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ULangTextButton* HistoryTab = MakeTab(TEXT("X - Chat history"));
	HistoryTab->OnTapped = [WeakThis](ULangTextButton*) { if (UOllamaWidget* Self = WeakThis.Get()) Self->SetShowingHistory(!Self->bShowingHistory); };
	HistoryTabText = HistoryTab->GetLabel();
	Tabs->AddChildToHorizontalBox(HistoryTab)->SetVerticalAlignment(VAlign_Bottom);

	// ── Input box + Send (swapped for a "Finish quest" button once a quest is handed in) ──
	UBorder* InputBox = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	InputBox->SetBrush(Rounded(FLinearColor::White, FVector4(22.f, 22.f, 22.f, 22.f), CreamEdge, 3.f));
	InputBox->SetPadding(FMargin(16.f, 10.f));
	Column->AddChildToVerticalBox(InputBox);
	InputArea = InputBox;

	FinishQuestButton = MakeButton(WidgetTree, TEXT("Finish quest   (Enter)"), Gold, Ink, 20, 22.f, FMargin(24.f, 14.f));
	FinishQuestButton->SetFocusable(false);
	FinishQuestButton->SetCursor(EMouseCursor::Hand);
	FinishQuestButton->OnTapped = [WeakThis](ULangTextButton*) { if (UOllamaWidget* Self = WeakThis.Get()) Self->FinishQuest(); };
	FinishQuestButton->SetVisibility(ESlateVisibility::Collapsed);
	Column->AddChildToVerticalBox(FinishQuestButton);
	UHorizontalBox* InputRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	InputBox->SetContent(InputRow);
	PromptInput = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass());
	if (UHorizontalBoxSlot* S = InputRow->AddChildToHorizontalBox(PromptInput))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetVerticalAlignment(VAlign_Center);
	}
	ULangTextButton* SendButton = WidgetTree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
	SendButton->SetFocusable(false);
	SendButton->SetStyle(Button(DialogueStyle::Send, FVector4(16.f, 16.f, 16.f, 16.f)));
	SubmitButton = SendButton;
	UTextBlock* SendLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	SendLabel->SetText(FText::FromString(TEXT("Send")));
	SendLabel->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	SetFont(SendLabel, 16, true);
	SubmitButton->SetContent(SendLabel);
	if (UHorizontalBoxSlot* S = InputRow->AddChildToHorizontalBox(SubmitButton))
	{
		S->SetVerticalAlignment(VAlign_Center);
		S->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
	}

	// ── E - Exit badge, bottom-right corner of the screen ──
	UBorder* ExitBadge = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	ExitBadge->SetBrush(Rounded(Badge, FVector4(10.f, 10.f, 10.f, 10.f)));
	ExitBadge->SetPadding(FMargin(14.f, 6.f));
	UTextBlock* ExitText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	ExitText->SetText(FText::FromString(TEXT("E - Exit")));
	ExitText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	SetFont(ExitText, 15, true);
	ExitBadge->SetContent(ExitText);
	if (UOverlaySlot* S = Root->AddChildToOverlay(ExitBadge))
	{
		S->SetHorizontalAlignment(HAlign_Right);
		S->SetVerticalAlignment(VAlign_Bottom);
		S->SetPadding(FMargin(24.f));
	}
}

void UOllamaWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true); // So the panel can hold keyboard focus for its hotkeys when the player isn't typing.

	if (SubmitButton)
	{
		SubmitButton->OnClicked.AddUniqueDynamic(this, &UOllamaWidget::OnSubmitClicked);
	}
	if (PromptInput)
	{
		PromptInput->OnTextCommitted.AddUniqueDynamic(this, &UOllamaWidget::OnPromptCommitted);
	}
	RefreshFeedbackCard();
}

void UOllamaWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (BankPulse > 0.f && BankTabButton)
	{
		constexpr float PulseSeconds = 0.3f;
		BankPulse = FMath::Max(0.f, BankPulse - InDeltaTime);
		const float Scale = 1.f + 0.22f * FMath::Sin(PI * BankPulse / PulseSeconds);
		BankTabButton->SetRenderScale(FVector2D(Scale, Scale));
	}

	// Points tab: only touch the text when the number changes.
	if (PointsText)
	{
		const ULearnerSubsystem* Learner = GetGameInstance() ? GetGameInstance()->GetSubsystem<ULearnerSubsystem>() : nullptr;
		const int32 Points = Learner ? Learner->GetPoints() : 0;
		if (Points != ShownPoints)
		{
			ShownPoints = Points;
			PointsText->SetText(FText::FromString(FString::Printf(TEXT("Points  %d"), Points)));
		}
	}

	// Waiting for an NPC line (see ENpcWait).
	if (WaitState == ENpcWait::Pause)
	{
		WaitTimer += InDeltaTime;
		if (WaitTimer >= WaitPauseSeconds)
		{
			if (PendingNpcLine)
			{
				FinishNpcWait(); // Arrived during the pause: no template needed.
			}
			else if (bUseTemplateLines)
			{
				WaitState = ENpcWait::Template;
				const ELearningLanguage Language = ConversationPartner ? ConversationPartner->Language : ELearningLanguage::English;
				SetWaitText(FString(), true);   // the continue hint
				ShowNpcLine(ULanguageLibrary::GetFillerLine(Language, bWaitOpening), true); // coloured, tappable words like a real line
			}
			else
			{
				WaitState = ENpcWait::Thinking;
			}
		}
	}
	if (WaitState == ENpcWait::Pause || WaitState == ENpcWait::Thinking)
	{
		// Animated thinking dots: ".", "..", "...", repeat.
		DotsTimer += InDeltaTime;
		if (DotsTimer >= 0.35f || DotsCount == 0)
		{
			DotsTimer = 0.f;
			DotsCount = DotsCount % 3 + 1;
			SetWaitText(FString::ChrN(DotsCount, TEXT('.')), false);
		}
	}

	// Word-by-word reveal of the NPC's line.
	if (PendingReveal.Num() > 0)
	{
		RevealTimer += InDeltaTime;
		while (PendingReveal.Num() > 0 && RevealTimer >= WordRevealInterval)
		{
			RevealTimer -= WordRevealInterval;
			if (UWidget* Next = PendingReveal[0].Get())
			{
				Next->SetVisibility(ESlateVisibility::Visible);
			}
			PendingReveal.RemoveAt(0);
		}
	}
}

FReply UOllamaWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();

	// Typing: keys reaching here were not used by the input box. Swallow them so letters like E or W
	// don't also reach the player character (E would end the conversation mid-word).
	if (PromptInput && PromptInput->HasKeyboardFocus())
	{
		if (Key == EKeys::Escape)
		{
			FocusPanel();
		}
		return FReply::Handled();
	}

	if ((Key == EKeys::Enter || Key == EKeys::SpaceBar) && WaitState == ENpcWait::Template)
	{
		AdvanceTemplate();
		return FReply::Handled();
	}
	if (Key == EKeys::Enter || Key == EKeys::SpaceBar)
	{
		if (PendingReveal.Num() > 0)
		{
			// Skip the reveal: show the rest of the line at once.
			for (const TWeakObjectPtr<UWidget>& W : PendingReveal)
			{
				if (W.IsValid()) W->SetVisibility(ESlateVisibility::Visible);
			}
			PendingReveal.Reset();
			return FReply::Handled();
		}
		if (Key == EKeys::Enter && bFinishQuestShown)
		{
			FinishQuest();
			return FReply::Handled();
		}
		if (Key == EKeys::Enter)
		{
			if (!bBusy)
			{
				FocusInput(); // Not while the NPC is still answering.
			}
			return FReply::Handled();
		}
	}
	if (Key == EKeys::W)
	{
		OpenWordBank();
		return FReply::Handled();
	}
	if (Key == EKeys::X)
	{
		SetShowingHistory(!bShowingHistory);
		return FReply::Handled();
	}
	// Everything else (E to exit included) goes on to the player character.
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UOllamaWidget::FocusInput()
{
	if (PromptInput)
	{
		PromptInput->SetKeyboardFocus();
	}
}

void UOllamaWidget::FocusPanel()
{
	SetKeyboardFocus();
}

void UOllamaWidget::OpenWordBank()
{
	APlayerController* PC = GetOwningPlayer();
	if (ALangGameHUD* HUD = PC ? Cast<ALangGameHUD>(PC->GetHUD()) : nullptr)
	{
		HUD->OpenLibrary(true); // Pauses the conversation; closing the library comes back here.
	}
}

void UOllamaWidget::ShowFinishQuest(bool bShow)
{
	bFinishQuestShown = bShow && FinishQuestButton != nullptr;
	if (FinishQuestButton)
	{
		FinishQuestButton->SetVisibility(bFinishQuestShown ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (InputArea)
	{
		// The quest is done: nothing more to say here, so the input row makes way for the button.
		InputArea->SetVisibility(bFinishQuestShown ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}
	if (bFinishQuestShown)
	{
		FocusPanel(); // So Enter presses the button.
	}
}

void UOllamaWidget::FinishQuest()
{
	if (!bFinishQuestShown)
	{
		return;
	}
	ShowFinishQuest(false);
	APlayerController* PC = GetOwningPlayer();
	if (ALangGameHUD* HUD = PC ? Cast<ALangGameHUD>(PC->GetHUD()) : nullptr)
	{
		HUD->CelebrateQuest(FinishedQuestCoins);
	}
}

void UOllamaWidget::ResumeConversation()
{
	FocusPanel();
}

void UOllamaWidget::SetShowingHistory(bool bShow)
{
	if (!SpeechSwitcher || !ChatHistory)
	{
		return;
	}
	bShowingHistory = bShow;
	SpeechSwitcher->SetActiveWidgetIndex(bShow ? 1 : 0);
	if (HistoryTabText)
	{
		HistoryTabText->SetText(FText::FromString(bShow ? TEXT("X - Back") : TEXT("X - Chat history")));
	}
	if (bShow)
	{
		ChatHistory->ScrollToEnd();
	}
}

void UOllamaWidget::RefreshFeedbackCard()
{
	if (!FeedbackCard)
	{
		return;
	}
	const bool bHasFeedback = FeedbackText && !FeedbackText->GetText().IsEmpty();
	const bool bHasWordInfo = WordInfoText && !WordInfoText->GetText().IsEmpty();
	if (FeedbackText) FeedbackText->SetVisibility(bHasFeedback ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (WordInfoText) WordInfoText->SetVisibility(bHasWordInfo ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	FeedbackCard->SetVisibility(bHasFeedback || bHasWordInfo ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}

void UOllamaWidget::FindWordGrammar(const FString& Word, FString& OutPos, FString& OutGender) const
{
	OutPos.Reset();
	OutGender.Reset();
	if (!ConversationPartner)
	{
		return;
	}
	if (const FString* Found = ConversationPartner->LastLineWordPos.Find(Word))
	{
		OutPos = *Found;
	}
	if (const FString* Found = ConversationPartner->LastLineWordGender.Find(Word))
	{
		OutGender = *Found;
	}
	if (OutPos.IsEmpty() || (OutPos == TEXT("noun") && OutGender.IsEmpty()))
	{
		// Not from the API (e.g. offline): use what a past lookup of the word said.
		ULearnerSubsystem* Learner = GetGameInstance() ? GetGameInstance()->GetSubsystem<ULearnerSubsystem>() : nullptr;
		FWordInfo Info;
		if (Learner && Learner->FindWordInfo(Word, ConversationPartner->Language, Info))
		{
			if (OutPos.IsEmpty()) OutPos = Info.PartOfSpeech.ToLower();
			if (OutGender.IsEmpty() && OutPos == TEXT("noun")) OutGender = Info.Gender.ToLower();
		}
	}
}

UOllamaWidget::FWordLook UOllamaWidget::LookForWord(const FString& Word) const
{
	FString Pos, Gender;
	FindWordGrammar(Word, Pos, Gender);

	FWordLook Look;
	const FLinearColor* PosColor = Pos.IsEmpty() ? nullptr : PartOfSpeechColors.Find(Pos);
	Look.Text = PosColor ? *PosColor : WordColor;
	const FLinearColor* GenderColor = Gender.IsEmpty() ? nullptr : GenderColors.Find(Gender);

	if (Pos == TEXT("noun"))
	{
		// Nouns: a rounded highlight in a light tint of their gender, the word itself in the gender's colour.
		Look.bHighlight = true;
		Look.Highlight = GenderColor ? FMath::Lerp(*GenderColor, FLinearColor::White, 0.8f) : NounHighlight;
		if (GenderColor) Look.Text = *GenderColor;
	}
	else if (Pos == TEXT("adjective") && GenderColor)
	{
		Look.Text = *GenderColor; // Matches the noun it describes.
	}
	return Look;
}

// ---------------------------------------------------------------------------
// Conversation lifecycle
// ---------------------------------------------------------------------------

void UOllamaWidget::BeginConversation(ACharacter_NPC* NPC)
{
	const int32 Serial = ++ConversationSerial;
	ConversationPartner = NPC;
	CurrentLine.Reset();
	CurrentQuestId = INDEX_NONE;

	if (SpeakerNameText)
	{
		SpeakerNameText->SetText(FText::FromString(NPC ? NPC->DisplayName : FString()));
	}
	if (PromptInput)
	{
		PromptInput->SetText(FText::GetEmpty());
		if (NPC)
		{
			PromptInput->SetHintText(FText::FromString(FString::Printf(TEXT("Press Enter to write in %s..."),
				*ULanguageLibrary::GetLanguageName(NPC->Language))));
		}
	}
	if (ResponseWords)
	{
		ResponseWords->ClearChildren();
	}
	PendingReveal.Reset();
	if (ChatHistory)
	{
		ChatHistory->ClearChildren(); // Each conversation starts with an empty history.
	}
	SetShowingHistory(false);
	ShowFinishQuest(false);
	SetFeedback(FString());
	SetWordInfo(FString());
	FocusPanel(); // Hotkeys first; Enter (or a click on the box) starts typing.

	UDialogueSubsystem* Dialogue = GetWorld() ? GetWorld()->GetSubsystem<UDialogueSubsystem>() : nullptr;
	if (!NPC || !Dialogue)
	{
		return;
	}

	SetBusy(true);
	BeginNpcWait(true);
	TWeakObjectPtr<UOllamaWidget> WeakThis(this);
	Dialogue->OpenConversation(NPC, [WeakThis, Serial](const FString& Line, int32 QuestId, const FString& QuestUpdate)
	{
		UOllamaWidget* Self = WeakThis.Get();
		if (!Self || Self->ConversationSerial != Serial)
		{
			return;
		}
		Self->DeliverNpcLine([WeakThis, Serial, Line, QuestId, QuestUpdate]()
		{
			UOllamaWidget* S = WeakThis.Get();
			if (!S || S->ConversationSerial != Serial)
			{
				return;
			}
			S->CurrentQuestId = QuestId;
			S->AppendChatLine(false, Line);
			S->SetBusy(false);
			S->ShowNpcLine(Line);
			if (!QuestUpdate.IsEmpty())
			{
				S->SetFeedback(QuestUpdate); // e.g. "New quest: ask Jeremy about roses, then come back to Teighnuh."
			}
		});
	});
}

void UOllamaWidget::EndConversation()
{
	++ConversationSerial;
	CancelNpcWait(); // Before clearing the partner: stops their thinking animation.
	ConversationPartner = nullptr;
	PendingReveal.Reset();
	SetBusy(false);
}

// ---------------------------------------------------------------------------
// Player input
// ---------------------------------------------------------------------------

void UOllamaWidget::OnSubmitClicked()
{
	SubmitPrompt();
}

// Fires whenever the text box loses focus or Enter is pressed; only Enter should send the message.
void UOllamaWidget::OnPromptCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter)
	{
		SubmitPrompt();
	}
}

void UOllamaWidget::SubmitPrompt()
{
	if (bBusy || !PromptInput || !ConversationPartner)
	{
		return;
	}
	const FString Prompt = PromptInput->GetText().ToString().TrimStartAndEnd();
	if (Prompt.IsEmpty())
	{
		FocusPanel(); // Enter on an empty box leaves it, so the hotkeys work again.
		return;
	}
	UDialogueSubsystem* Dialogue = GetWorld() ? GetWorld()->GetSubsystem<UDialogueSubsystem>() : nullptr;
	if (!Dialogue)
	{
		return;
	}

	PromptInput->SetText(FText::GetEmpty());
	FocusPanel();
	UGameSoundSubsystem::Play(this, ELangSound::SendMessage);
	SetFeedback(FString::Printf(TEXT("You: %s"), *Prompt));
	AppendChatLine(true, Prompt); // Shown straight away, before the reply arrives.
	SetBusy(true);
	BeginNpcWait(false); // The NPC visibly mulls it over while the reply is generated.

	const int32 Serial = ConversationSerial;
	TWeakObjectPtr<UOllamaWidget> WeakThis(this);
	Dialogue->SendPlayerMessage(ConversationPartner, Prompt, [WeakThis, Serial, Prompt](const FPlayerMessageOutcome& Outcome)
	{
		UOllamaWidget* Waiting = WeakThis.Get();
		if (!Waiting || Waiting->ConversationSerial != Serial)
		{
			return;
		}
		Waiting->DeliverNpcLine([WeakThis, Serial, Prompt, Outcome]()
		{
		UOllamaWidget* Self = WeakThis.Get();
		if (!Self || Self->ConversationSerial != Serial)
		{
			return;
		}
		Self->SetBusy(false);
		// The sentence's points are paid now, with the reply on screen (not when the message was sent).
		FPlayerMessageOutcome Shown = Outcome;
		if (UDialogueSubsystem* D = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UDialogueSubsystem>() : nullptr)
		{
			D->AwardTurnPoints(Shown);
		}
		Self->CurrentQuestId = Shown.QuestId;
		Self->AppendChatLine(false, Shown.NpcReply);
		Self->ShowNpcLine(Shown.NpcReply);
		Self->SetFeedback(DescribeOutcome(Prompt, Shown));

		// Quest handed in: the player reads the reply and reward, then closes the chat with "Finish quest".
		// (The next quest is already being lined up; see UQuestSubsystem::StartNextQuest.)
		if (Shown.Beat == ENPCDialogueBeat::ReportAccepted)
		{
			Self->FinishedQuestCoins = Shown.CoinsAwarded;
			Self->ShowFinishQuest(true);
		}
		});
	});
}

// ---------------------------------------------------------------------------
// Display
// ---------------------------------------------------------------------------

void UOllamaWidget::SetBusy(bool bInBusy)
{
	bBusy = bInBusy;
	if (SubmitButton)
	{
		SubmitButton->SetIsEnabled(!bInBusy);
	}
	// No typing while the NPC's line is on its way (pause, template line, thinking dots). The W - Bank and
	// X - Chat history tabs stay usable.
	if (PromptInput)
	{
		if (bInBusy && PromptInput->HasKeyboardFocus())
		{
			FocusPanel();
		}
		PromptInput->SetIsEnabled(!bInBusy);
	}
	if (bInBusy)
	{
		if (ResponseWords)
		{
			ResponseWords->ClearChildren();
		}
		PendingReveal.Reset();
		if (ResponseText)
		{
			ResponseText->SetText(FText::GetEmpty()); // BeginNpcWait fills it (dots / template line).
			ResponseText->SetVisibility(ESlateVisibility::Visible);
		}
	}
}

// ---------------------------------------------------------------------------
// Waiting for an NPC line (hides the API's latency; see ENpcWait in the header)
// ---------------------------------------------------------------------------

void UOllamaWidget::BeginNpcWait(bool bOpening)
{
	WaitState = ENpcWait::Pause;
	bWaitOpening = bOpening;
	WaitTimer = 0.f;
	WaitPauseSeconds = bOpening ? OpeningThinkSeconds : ReplyThinkSeconds;
	DotsTimer = 0.f;
	DotsCount = 0; // Next tick draws the first dot.
	PendingNpcLine = nullptr;
	SetWaitText(FString(), false);
	if (ConversationPartner && ConversationPartner->CharacterAnimation)
	{
		ConversationPartner->CharacterAnimation->StartThinking(); // After the hello wave, if it's still going.
	}
}

void UOllamaWidget::DeliverNpcLine(TFunction<void()> Show)
{
	if (WaitState == ENpcWait::None)
	{
		Show();
		return;
	}
	PendingNpcLine = MoveTemp(Show);
	if (WaitState == ENpcWait::Thinking)
	{
		FinishNpcWait(); // The player already continued past the template: show it now.
	}
	// Pause: shown when the pause ends. Template: shown when the player continues.
}

void UOllamaWidget::AdvanceTemplate()
{
	if (WaitState != ENpcWait::Template)
	{
		return;
	}
	if (PendingNpcLine)
	{
		FinishNpcWait();
	}
	else
	{
		WaitState = ENpcWait::Thinking;
		DotsTimer = 0.f;
		DotsCount = 0;
	}
}

void UOllamaWidget::FinishNpcWait()
{
	WaitState = ENpcWait::None;
	SetWaitText(FString(), false);
	if (ConversationPartner && ConversationPartner->CharacterAnimation)
	{
		ConversationPartner->CharacterAnimation->StopThinking(); // Hand comes down, then the line's own emote.
	}
	TFunction<void()> Show = MoveTemp(PendingNpcLine);
	PendingNpcLine = nullptr;
	if (Show)
	{
		Show();
	}
}

void UOllamaWidget::CancelNpcWait()
{
	if (WaitState != ENpcWait::None && ConversationPartner && ConversationPartner->CharacterAnimation)
	{
		ConversationPartner->CharacterAnimation->StopThinking();
	}
	WaitState = ENpcWait::None;
	PendingNpcLine = nullptr;
	SetWaitText(FString(), false);
}

void UOllamaWidget::SetWaitText(const FString& Text, bool bShowContinue)
{
	if (!Text.IsEmpty() && ResponseWords)
	{
		// Thinking dots replace a filler line shown as word buttons.
		ResponseWords->ClearChildren();
		PendingReveal.Reset();
	}
	if (ResponseText)
	{
		ResponseText->SetText(FText::FromString(Text));
		ResponseText->SetVisibility(ESlateVisibility::Visible);
	}
	if (ContinueHint)
	{
		ContinueHint->SetVisibility(bShowContinue ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

FReply UOllamaWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// Clicking anywhere on the panel that isn't a button / the input box continues past a template line.
	// (Not while the chat history is open: the template line isn't on screen then.)
	if (WaitState == ENpcWait::Template && !bShowingHistory && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		AdvanceTemplate();
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

/*
 * Displays an NPC line. With a ResponseWords wrap box, the line is split on spaces and each chunk becomes
 * its own flat button, so every word can be tapped. The wrap box flows them onto new lines like text.
 *
 * Each button shows the original chunk ("Hola,") but carries a word-bank word as its payload:
 *   - If the API tokenized the line (NPC->LastLineWords), the payload is the API word that matches the chunk,
 *     e.g. chunk "l'église" -> "église". The API's list is also what goes into the word bank, so words a
 *     space split would miss (like "el" inside "del") are included.
 *   - Otherwise the payload is the chunk itself, normalized ("hola").
 * Names, numbers and words the API rejected are shown as plain text: not tappable, not added to the bank.
 */
void UOllamaWidget::ShowNpcLine(const FString& Line, bool bFiller)
{
	// Kept so word lookups can send the full sentence as context (helps the API disambiguate).
	CurrentLine = Line;

	ULearnerSubsystem* Learner = GetGameInstance()->GetSubsystem<ULearnerSubsystem>();
	const UDialogueSubsystem* Dialogue = GetWorld() ? GetWorld()->GetSubsystem<UDialogueSubsystem>() : nullptr;
	const TSet<FString> Names = Dialogue ? Dialogue->GetNameWords() : TSet<FString>();
	const ELearningLanguage Language = ConversationPartner ? ConversationPartner->Language : ELearningLanguage::English;
	// A filler line isn't the API's line, so its words are matched chunk by chunk.
	const TArray<FString> ApiWords = (ConversationPartner && !bFiller) ? ConversationPartner->LastLineWords : TArray<FString>();

	// Is this a word the player should be able to tap and collect?
	auto IsVocabulary = [&](const FString& Word)
	{
		return !Word.IsEmpty() && ULanguageLibrary::HasLetter(Word) && !Names.Contains(Word)
			&& !(Learner && Learner->IsRejectedWord(Word, Language));
	};

	TArray<FString> Chunks;
	Line.ParseIntoArrayWS(Chunks);

	// Words the NPC "used": they go into the bank, but only earn points when tapped.
	// The API's tokenization is preferred; otherwise each chunk counts as a word.
	TArray<FString> SeenWords;
	if (ApiWords.Num() > 0)
	{
		SeenWords = ApiWords.FilterByPredicate(IsVocabulary);
	}
	else
	{
		for (const FString& Chunk : Chunks)
		{
			const FString Word = ULanguageLibrary::NormalizeWord(Chunk);
			if (IsVocabulary(Word)) SeenWords.Add(Word);
		}
	}
	if (Learner && ConversationPartner && !bFiller)
	{
		Learner->RegisterNpcWordsSeen(SeenWords, Language);
	}
	if (ConversationPartner)
	{
		PrefetchWordInfo(SeenWords, Language, Line); // So tapping a word is instant.
	}

	if (!ResponseWords)
	{
		// No WrapBox in the Widget Blueprint: plain, non-tappable text.
		if (ResponseText)
		{
			ResponseText->SetText(FText::FromString(Line));
		}
		return;
	}

	if (ResponseText)
	{
		ResponseText->SetText(FText::GetEmpty());
		ResponseText->SetVisibility(ESlateVisibility::Collapsed);
	}
	ResponseWords->ClearChildren();
	PendingReveal.Reset();
	RevealTimer = 0.f;

	TWeakObjectPtr<UOllamaWidget> WeakThis(this);
	for (const FString& Chunk : Chunks)
	{
		const FString Word = MatchChunkToWord(ULanguageLibrary::NormalizeWord(Chunk), ApiWords);
		UWidget* Child = nullptr;
		if (!IsVocabulary(Word))
		{
			// Punctuation, numbers, names, rejected words: shown, but not tappable.
			UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			Text->SetText(FText::FromString(Chunk));
			Text->SetFont(LangUI::Font(WordFontSize));
			if (SpeechSwitcher) // Built-in layout: dark text on the cream box.
			{
				Text->SetColorAndOpacity(FSlateColor(WordColor));
			}
			Child = Text;
		}
		else
		{
			ULangTextButton* Button = WidgetTree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
			Button->Setup(WidgetTree, Chunk, Word, WordFontSize);
			Button->SetFocusable(false); // Keyboard focus stays on the panel for its hotkeys.
			Button->SetCursor(EMouseCursor::Hand);

			// Coloured by part of speech; nouns get a rounded highlight (their gender's tint) and adjectives take
			// their noun's gender colour. Hovering shows a strong gold highlight, so it's clear what will be tapped.
			const FWordLook Look = LookForWord(Word);
			const FVector4 Corners = LangUI::Radius(10.f);
			const FLinearColor HoverEdge = FMath::Lerp(WordHoverColor, FLinearColor::Black, 0.3f);
			FButtonStyle Style;
			Style.SetNormal(LangUI::Rounded(Look.bHighlight ? Look.Highlight : FLinearColor::Transparent, Corners));
			Style.SetHovered(LangUI::Rounded(WordHoverColor, Corners, HoverEdge, 2.f));
			Style.SetPressed(LangUI::Rounded(FMath::Lerp(WordHoverColor, FLinearColor::Black, 0.15f), Corners, HoverEdge, 2.f));
			Style.SetDisabled(LangUI::Rounded(FLinearColor::Transparent, Corners));
			Style.SetNormalPadding(FMargin(4.f, 1.f));
			Style.SetPressedPadding(FMargin(4.f, 1.f));
			Button->SetStyle(Style);
			Button->SetBackgroundColor(FLinearColor::White);
			if (UTextBlock* Label = Button->GetLabel())
			{
				// Designed layouts keep their own colour unless a match is found.
				if (SpeechSwitcher || Look.Text != WordColor)
				{
					Label->SetColorAndOpacity(FSlateColor(Look.Text));
				}
			}
			Button->OnTapped = [WeakThis](ULangTextButton* Tapped)
			{
				if (UOllamaWidget* Self = WeakThis.Get())
				{
					Self->HandleWordTapped(Tapped);
				}
			};
			Child = Button;
		}
		if (UWrapBoxSlot* WordSlot = ResponseWords->AddChildToWrapBox(Child))
		{
			// Word buttons have 4px padding inside (room for the highlight); plain text gets the same outside.
			const bool bPlainText = Child->IsA<UTextBlock>();
			WordSlot->SetPadding(bPlainText ? FMargin(4.f, 1.f, 4.f, 4.f) : FMargin(0.f, 0.f, 0.f, 3.f));
		}
		if (WordRevealInterval > 0.f)
		{
			// Hidden (not collapsed) keeps its space, so the line doesn't reflow as words appear.
			Child->SetVisibility(ESlateVisibility::Hidden);
			PendingReveal.Add(Child);
		}
	}
}

FString UOllamaWidget::MatchChunkToWord(const FString& NormalizedChunk, const TArray<FString>& ApiWords)
{
	if (ApiWords.IsEmpty() || ApiWords.Contains(NormalizedChunk))
	{
		return NormalizedChunk;
	}
	// The API split this chunk differently (e.g. "l'église" -> "la", "église"): use the longest API word
	// found inside it, which is the meaningful part to tap.
	FString Best;
	for (const FString& Word : ApiWords)
	{
		if (Word.Len() > Best.Len() && NormalizedChunk.Contains(Word))
		{
			Best = Word;
		}
	}
	return Best.IsEmpty() ? NormalizedChunk : Best;
}

void UOllamaWidget::SetFeedback(const FString& Text)
{
	if (FeedbackText)
	{
		FeedbackText->SetText(FText::FromString(Text));
	}
	RefreshFeedbackCard();
}

void UOllamaWidget::SetWordInfo(const FString& Text)
{
	if (WordInfoText)
	{
		WordInfoText->SetText(FText::FromString(Text));
	}
	RefreshFeedbackCard();
}

void UOllamaWidget::AppendChatLine(bool bFromPlayer, const FString& Text)
{
	if (!ChatHistory || Text.IsEmpty())
	{
		return;
	}

	const FString Speaker = bFromPlayer
		? FString(TEXT("You"))
		: (ConversationPartner ? ConversationPartner->DisplayName : FString(TEXT("NPC")));

	UTextBlock* Line = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Line->SetText(FText::FromString(FString::Printf(TEXT("%s:  %s"), *Speaker, *Text)));
	Line->SetColorAndOpacity(FSlateColor(bFromPlayer ? PlayerChatColor : NpcChatColor));
	Line->SetAutoWrapText(true);
	Line->SetFont(LangUI::Font(ChatFontSize));

	if (UScrollBoxSlot* LineSlot = Cast<UScrollBoxSlot>(ChatHistory->AddChild(Line)))
	{
		LineSlot->SetPadding(FMargin(0.f, 2.f, 0.f, 4.f));
	}

	// The new line hasn't been measured yet this frame, so scrolling now would stop just short of it.
	// Scroll on the next tick, once layout has caught up.
	TWeakObjectPtr<UOllamaWidget> WeakThis(this);
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick([WeakThis]()
		{
			UOllamaWidget* Self = WeakThis.Get();
			if (Self && Self->ChatHistory)
			{
				Self->ChatHistory->ScrollToEnd();
			}
		});
	}
}

// ---------------------------------------------------------------------------
// Word tapping
// ---------------------------------------------------------------------------

/*
 * Word tap: (1) record the tap in the word bank (points the first time), then (2) show the word's info,
 * either from the session cache or by asking the API. Only successful lookups are cached, so a failed
 * lookup is retried next time the word is tapped.
 */
void UOllamaWidget::HandleWordTapped(ULangTextButton* Button)
{
	if (!Button || !ConversationPartner)
	{
		return;
	}
	const ELearningLanguage Language = ConversationPartner->Language;
	const FString Word = Button->Payload;
	UGameSoundSubsystem::Play(this, ELangSound::WordTap);

	ULearnerSubsystem* Learner = GetGameInstance()->GetSubsystem<ULearnerSubsystem>();
	if (Learner)
	{
		const int32 Points = Learner->RegisterNpcWordTapped(Word, Language);
		if (Points > 0)
		{
			SendWordToBank(Button, Word); // Only the first tap: the word is new.
			SetFeedback(FString::Printf(TEXT("New word: %s  +%d points"), *Word, Points));

			// Credit the points to the quest this line is about, for the journal's per-quest total.
			if (UQuestSubsystem* Quests = GetWorld() ? GetWorld()->GetSubsystem<UQuestSubsystem>() : nullptr)
			{
				Quests->AddQuestPoints(CurrentQuestId, Points);
			}
		}

		FWordInfo Cached;
		if (Learner->FindWordInfo(Word, Language, Cached))
		{
			SetWordInfo(DescribeWordInfo(Cached));
			return;
		}
	}

	if (PendingWordInfo.Contains(Word))
	{
		// Its info is already on the way (prefetched with the line): show it when it lands.
		TappedPendingWord = Word;
		SetWordInfo(FString::Printf(TEXT("%s ..."), *Word));
		return;
	}
	LookUpWord(Word, Language);
}

void UOllamaWidget::LookUpWord(const FString& Word, ELearningLanguage Language)
{
	ULangApiSubsystem* Api = GetGameInstance()->GetSubsystem<ULangApiSubsystem>();
	if (!Api)
	{
		return;
	}
	SetWordInfo(FString::Printf(TEXT("%s ..."), *Word));

	const int32 Serial = ConversationSerial;
	TWeakObjectPtr<UOllamaWidget> WeakThis(this);
	Api->GetWordInfo(Language, Word, CurrentLine, [WeakThis, Serial, Word, Language](bool bSucceeded, const FWordInfo& Info)
	{
		UOllamaWidget* Self = WeakThis.Get();
		if (!Self)
		{
			return;
		}
		if (bSucceeded)
		{
			if (ULearnerSubsystem* L = Self->GetGameInstance()->GetSubsystem<ULearnerSubsystem>())
			{
				L->StoreWordInfo(Word, Language, Info);
			}
		}
		if (Self->ConversationSerial == Serial)
		{
			Self->ShowWordInfoResult(Word, Language, bSucceeded, Info);
		}
	});
}

void UOllamaWidget::ShowWordInfoResult(const FString& Word, ELearningLanguage Language, bool bSucceeded, const FWordInfo& Info)
{
	if (bSucceeded && !Info.bIsWord)
	{
		// StoreWordInfo has already removed it from the word bank.
		SetWordInfo(FString::Printf(TEXT("\"%s\" isn't a %s word (a name, typo or borrowed word), so it's been left out of your word bank."),
			*Word, *ULanguageLibrary::GetLanguageName(Language)));
	}
	else
	{
		SetWordInfo(bSucceeded ? DescribeWordInfo(Info) : FString::Printf(TEXT("%s: couldn't look this word up."), *Word));
	}
}

void UOllamaWidget::PrefetchWordInfo(const TArray<FString>& Words, ELearningLanguage Language, const FString& Line)
{
	ULangApiSubsystem* Api = GetGameInstance()->GetSubsystem<ULangApiSubsystem>();
	ULearnerSubsystem* Learner = GetGameInstance()->GetSubsystem<ULearnerSubsystem>();
	if (!Api || !Learner)
	{
		return;
	}
	TArray<FString> Missing;
	for (const FString& Word : Words)
	{
		FWordInfo Cached;
		if (!Word.IsEmpty() && !PendingWordInfo.Contains(Word) && !Learner->FindWordInfo(Word, Language, Cached))
		{
			Missing.AddUnique(Word);
		}
	}
	if (Missing.Num() == 0)
	{
		return;
	}
	PendingWordInfo.Append(Missing);

	TWeakObjectPtr<UOllamaWidget> WeakThis(this);
	const int32 Serial = ConversationSerial;
	Api->GetLineWordsInfo(Language, Missing, Line, [WeakThis, Serial, Missing, Language](bool bSucceeded, const TArray<FWordInfo>& Infos)
	{
		UOllamaWidget* Self = WeakThis.Get();
		if (!Self)
		{
			return;
		}
		for (const FString& Word : Missing)
		{
			Self->PendingWordInfo.Remove(Word);
		}
		ULearnerSubsystem* L = Self->GetGameInstance()->GetSubsystem<ULearnerSubsystem>();
		if (bSucceeded && L)
		{
			for (const FWordInfo& Info : Infos)
			{
				const FString Word = ULanguageLibrary::NormalizeWord(Info.Word);
				if (Missing.Contains(Word))
				{
					L->StoreWordInfo(Word, Language, Info);
				}
			}
		}
		// A word tapped while this was on its way: show it now, or look it up alone if the batch didn't cover it.
		const FString Tapped = Self->TappedPendingWord;
		if (!Tapped.IsEmpty() && Missing.Contains(Tapped))
		{
			Self->TappedPendingWord.Reset();
			if (Self->ConversationSerial != Serial)
			{
				return;
			}
			FWordInfo Info;
			if (L && L->FindWordInfo(Tapped, Language, Info))
			{
				Self->ShowWordInfoResult(Tapped, Language, true, Info);
			}
			else
			{
				Self->LookUpWord(Tapped, Language);
			}
		}
	});
}

void UOllamaWidget::SendWordToBank(const UWidget* From, const FString& Word)
{
	APlayerController* PC = GetOwningPlayer();
	ALangGameHUD* HUD = PC ? Cast<ALangGameHUD>(PC->GetHUD()) : nullptr;
	UEffectsOverlayWidget* Effects = HUD ? HUD->GetEffects() : nullptr;
	if (!Effects || !BankTabButton)
	{
		return; // Designed layouts have no bank tab.
	}
	const FLinearColor Look = LookForWord(Word).Text;
	// Words in ink or grey would make dull sparkles; use gold for those.
	const FLinearColor Hsv = Look.LinearRGBToHSV(); // (hue, saturation, value)
	const bool bDull = Look == WordColor || Hsv.G < 0.5f || Hsv.B < 0.15f;
	const FLinearColor Sparkle = bDull ? FLinearColor(FColor(0xFF, 0xC8, 0x2E)) : Look;
	TWeakObjectPtr<UOllamaWidget> WeakThis(this);
	Effects->FlyTo(From, BankTabButton, Sparkle, [WeakThis]()
	{
		if (UOllamaWidget* Self = WeakThis.Get())
		{
			Self->BankPulse = 0.3f;
		}
	});
}

// ---------------------------------------------------------------------------
// Text formatting
// ---------------------------------------------------------------------------

// Builds the feedback text shown under the NPC's reply. Order of the checks matters:
//   check couldn't run -> offline fallback (not checked) -> passed -> list each spelling/grammar issue.
FString UOllamaWidget::DescribeOutcome(const FString& PlayerText, const FPlayerMessageOutcome& Outcome)
{
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("You: %s"), *PlayerText));

	const FInputCheckResult& Check = Outcome.Check;
	if (!Outcome.bCheckSucceeded)
	{
		Lines.Add(TEXT("Grammar check unavailable."));
	}
	else if (Check.bOffline && !Check.bPassed)
	{
		Lines.Add(TEXT("Grammar check unavailable (offline)."));
	}
	else if (Check.bPassed)
	{
		Lines.Add(Check.bOffline ? TEXT("(Offline mode: grammar not checked.)") : TEXT("Well written!"));
	}
	else
	{
		for (const FSpellingIssue& Issue : Check.Spelling)
		{
			Lines.Add(Issue.Suggestion.IsEmpty()
				? FString::Printf(TEXT("Spelling: \"%s\""), *Issue.Word)
				: FString::Printf(TEXT("Spelling: \"%s\" -> \"%s\""), *Issue.Word, *Issue.Suggestion));
		}
		for (const FGrammarRuleIssue& Issue : Check.Rules)
		{
			Lines.Add(Issue.Excerpt.IsEmpty()
				? FString::Printf(TEXT("Grammar: %s"), *Issue.Message)
				: FString::Printf(TEXT("Grammar: %s (\"%s\")"), *Issue.Message, *Issue.Excerpt));
		}
		if (Outcome.Beat == ENPCDialogueBeat::CorrectMistake)
		{
			Lines.Add(TEXT("Not counted: fix the mistakes and say it again."));
		}
	}

	if (Outcome.PointsAwarded > 0)
	{
		Lines.Add(Outcome.NewVerbForms.IsEmpty()
			? FString::Printf(TEXT("+%d points for new words"), Outcome.PointsAwarded)
			: FString::Printf(TEXT("+%d points for new words and verb forms: %s"), Outcome.PointsAwarded, *FString::Join(Outcome.NewVerbForms, TEXT(", "))));
	}
	if (Outcome.CoinsAwarded > 0)
	{
		Lines.Add(FString::Printf(TEXT("Quest complete!  +%d coins"), Outcome.CoinsAwarded));
	}
	if (!Outcome.QuestUpdate.IsEmpty())
	{
		Lines.Add(Outcome.QuestUpdate);
	}
	return FString::Join(Lines, TEXT("\n"));
}

FString UOllamaWidget::DescribeWordInfo(const FWordInfo& Info)
{
	TArray<FString> Details;
	if (!Info.PartOfSpeech.IsEmpty()) Details.Add(Info.PartOfSpeech);
	if (!Info.Gender.IsEmpty()) Details.Add(Info.Gender);

	FString Out = Info.Word;
	if (Details.Num() > 0)
	{
		Out += FString::Printf(TEXT("  (%s)"), *FString::Join(Details, TEXT(", ")));
	}
	if (!Info.Translation.IsEmpty())
	{
		Out += FString::Printf(TEXT("\n= %s"), *Info.Translation);
	}
	if (!Info.Lemma.IsEmpty() && !Info.Lemma.Equals(Info.Word, ESearchCase::IgnoreCase))
	{
		Out += FString::Printf(TEXT("\nDictionary form: %s"), *Info.Lemma);
	}
	if (!Info.Notes.IsEmpty())
	{
		Out += TEXT("\n") + Info.Notes;
	}
	return Out;
}
