/*
 * WordLibraryWidget implementation. See WordLibraryWidget.h for the views and training modes.
 *
 * Layout (built once): dark full-screen Border -> centred SizeBox -> VerticalBox:
 *   Title, Summary, Toolbar (wrap box of buttons), row [ScrollBox -> Body | side panel], Footer (wrap box of buttons).
 * Each view clears Toolbar / Body / Footer and refills them. The side panel is only shown by the list view.
 *
 * Every view change caused by a button press happens on the next tick (NextTick), because the new view
 * clears the panel that contains the button being pressed.
 */
#include "WordLibraryWidget.h"
#include "LangTextButton.h"
#include "LangUIStyle.h"
#include "InputCoreTypes.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "LangApiSubsystem.h"
#include "LangGameSettings.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace WordLibraryStyle
{
	// Dark text on the cream notebook (LangUIStyle.h).
	const FLinearColor TitleColor = LangUI::Ink;
	const FLinearColor BodyColor = LangUI::Ink;
	const FLinearColor DimColor = LangUI::InkSoft;
	const FLinearColor GoodColor = LangUI::GreenInk;
	const FLinearColor BadColor = LangUI::Danger;
	const FLinearColor GoldColor = LangUI::InkLabel;
	const FLinearColor ButtonTextColor = LangUI::Ink;

	/** Nunito: Black for big text (word headings), Bold otherwise. */
	void SetFontSize(UTextBlock* Text, int32 Size)
	{
		LangUI::SetFont(Text, Size, Size >= 22);
	}

	/** Adds Child to a vertical box or wrap box with the given padding. */
	void AddToPanel(UPanelWidget* Parent, UWidget* Child, const FMargin& Padding)
	{
		UPanelSlot* Slot = Parent->AddChild(Child);
		if (UVerticalBoxSlot* V = Cast<UVerticalBoxSlot>(Slot))
		{
			V->SetPadding(Padding);
		}
		else if (UWrapBoxSlot* W = Cast<UWrapBoxSlot>(Slot))
		{
			W->SetPadding(Padding);
		}
	}
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

TSharedRef<SWidget> UWordLibraryWidget::RebuildWidget()
{
	// Same pattern as the journal: fill the empty WidgetTree before Unreal builds the Slate version.
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	return Super::RebuildWidget();
}

void UWordLibraryWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true); // Needed to receive W (see NativeOnKeyDown).
}

FReply UWordLibraryWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const bool bTyping = AnswerBox && AnswerBox->HasKeyboardFocus();
	if (bOverDialogue && !bTyping && InKeyEvent.GetKey() == EKeys::W)
	{
		if (OnClose)
		{
			OnClose();
		}
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UWordLibraryWidget::BuildLayout()
{
	UBorder* Background = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Background->SetBrushColor(LangUI::Backdrop);
	Background->SetHorizontalAlignment(HAlign_Center);
	Background->SetVerticalAlignment(VAlign_Center);
	WidgetTree->RootWidget = Background;

	USizeBox* Frame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Frame->SetWidthOverride(1160.f);
	Frame->SetHeightOverride(640.f);
	Background->SetContent(Frame);

	UBorder* Notebook = LangUI::MakeBox(WidgetTree, LangUI::Cream, 28.f, FMargin(26.f, 22.f), LangUI::CreamEdge, 4.f);
	Frame->SetContent(Notebook);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Notebook->SetContent(Column);

	Title = LangUI::MakeText(WidgetTree, TEXT(""), 28, LangUI::EWeight::Black);
	Column->AddChildToVerticalBox(Title);

	Summary = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Summary->SetColorAndOpacity(FSlateColor(WordLibraryStyle::DimColor));
	Summary->SetAutoWrapText(true);
	WordLibraryStyle::SetFontSize(Summary, 14);
	WordLibraryStyle::AddToPanel(Column, Summary, FMargin(0.f, 4.f, 0.f, 8.f));

	Toolbar = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
	WordLibraryStyle::AddToPanel(Column, Toolbar, FMargin(0.f, 0.f, 0.f, 8.f));

	// Body scrolls and takes the remaining height, so the footer stays at the bottom. The side panel sits to its right.
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* RowSlot = Column->AddChildToVerticalBox(Row))
	{
		RowSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	if (UHorizontalBoxSlot* ScrollSlot = Row->AddChildToHorizontalBox(Scroll))
	{
		ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Scroll->AddChild(Body);

	USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	PanelSize->SetWidthOverride(330.f);
	UBorder* PanelBox = LangUI::MakeBox(WidgetTree, LangUI::Card, 20.f, FMargin(20.f, 18.f), LangUI::GoldEdge, 3.f);
	UScrollBox* PanelScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	SidePanel = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	PanelScroll->AddChild(SidePanel);
	PanelBox->SetContent(PanelScroll);
	PanelSize->SetContent(PanelBox);
	if (UHorizontalBoxSlot* PanelSlot = Row->AddChildToHorizontalBox(PanelSize))
	{
		PanelSlot->SetPadding(FMargin(16.f, 0.f, 0.f, 0.f));
		PanelSlot->SetVerticalAlignment(VAlign_Fill);
	}
	SidePanelFrame = PanelSize;
	SidePanelFrame->SetVisibility(ESlateVisibility::Collapsed);

	Footer = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
	WordLibraryStyle::AddToPanel(Column, Footer, FMargin(0.f, 12.f, 0.f, 0.f));
}

void UWordLibraryWidget::ResetView(const FString& InTitle)
{
	Title->SetText(FText::FromString(InTitle));
	Toolbar->ClearChildren();
	Body->ClearChildren();
	Footer->ClearChildren();
	SidePanel->ClearChildren();
	SidePanelFrame->SetVisibility(ESlateVisibility::Collapsed);
	Scroll->ScrollToStart();
	AnswerBox = nullptr;
}

// ---------------------------------------------------------------------------
// List view
// ---------------------------------------------------------------------------

void UWordLibraryWidget::ShowList()
{
	if (!Body)
	{
		return; // Not built yet; called again after AddToViewport.
	}
	ULearnerSubsystem* Learner = GetLearner();
	if (!Learner)
	{
		return;
	}
	const ELearningLanguage Language = GetLanguage();
	ResetView(TEXT("Word Library"));

	const TArray<FWordBankEntry> Words = Learner->GetWordBank(Language);
	const int32 Trainable = GetTrainableWords().Num();
	Summary->SetText(FText::FromString(FString::Printf(
		TEXT("%s   -   %d words, %d mastered, %d ready to train   -   %d coins%s"),
		*ULanguageLibrary::GetLanguageName(Language), Words.Num(), Learner->GetMasteredCount(Language), Trainable,
		Learner->GetCoins(), LookupStatus.IsEmpty() ? TEXT("") : *(TEXT("\n") + LookupStatus))));

	// Filters. The active one is shown in brackets.
	auto AddFilter = [this](const FString& Label, EFilter Value)
	{
		TWeakObjectPtr<UWordLibraryWidget> WeakThis(this);
		ULangTextButton* FilterButton = AddButton(Toolbar, Label, [WeakThis, Value]()
		{
			if (UWordLibraryWidget* Self = WeakThis.Get())
			{
				Self->Filter = Value;
				Self->NextTick([WeakThis]() { if (UWordLibraryWidget* S = WeakThis.Get()) S->ShowList(); });
			}
		}, true, 15);
		if (Filter == Value)
		{
			LangUI::StyleButton(FilterButton, LangUI::Gold, LangUI::Ink, 999.f, FMargin(16.f, 7.f));
		}
	};
	AddFilter(TEXT("All"), EFilter::All);
	AddFilter(TEXT("Used by me"), EFilter::Used);
	AddFilter(TEXT("Heard"), EFilter::Heard);
	AddFilter(TEXT("Not mastered"), EFilter::NotMastered);

	// Word cards in a grid: a colour band for the part of speech, the word, its translation, and five mastery pips.
	UWrapBox* Grid = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
	WordLibraryStyle::AddToPanel(Body, Grid, FMargin(0.f, 4.f, 0.f, 0.f));
	// Keep the selection if it's still listed under this filter; otherwise select the first listed word.
	if (!Words.ContainsByPredicate([this](const FWordBankEntry& E) { return E.Word == SelectedWord && PassesFilter(E); }))
	{
		const FWordBankEntry* First = Words.FindByPredicate([this](const FWordBankEntry& E) { return PassesFilter(E); });
		SelectedWord = First ? First->Word : FString();
	}
	int32 Shown = 0;
	for (const FWordBankEntry& Entry : Words)
	{
		if (!PassesFilter(Entry))
		{
			continue;
		}
		++Shown;

		FWordInfo Info;
		const bool bHasInfo = Learner->FindWordInfo(Entry.Word, Language, Info) && !Info.Translation.IsEmpty();
		const bool bMastered = Entry.Mastery >= ULearnerSubsystem::MaxMastery;

		UVerticalBox* CardLines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());

		USizeBox* BandSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		BandSize->SetHeightOverride(8.f);
		UBorder* Band = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Band->SetBrush(LangUI::Rounded(bHasInfo ? LangUI::PartOfSpeechBand(Info.PartOfSpeech) : LangUI::CreamEdge, FVector4(13.f, 13.f, 0.f, 0.f)));
		Band->SetBrushColor(FLinearColor::White);
		BandSize->SetContent(Band);
		CardLines->AddChildToVerticalBox(BandSize);

		UVerticalBox* Inner = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		if (UVerticalBoxSlot* InnerSlot = CardLines->AddChildToVerticalBox(Inner))
		{
			InnerSlot->SetPadding(FMargin(12.f, 8.f, 12.f, 10.f));
		}
		AddText(Inner, Entry.Word, 18, WordLibraryStyle::TitleColor)->SetFont(LangUI::Font(18, LangUI::EWeight::Black));
		FString Sub = TEXT("no translation yet");
		if (bHasInfo)
		{
			Sub = Info.PartOfSpeech.IsEmpty() ? Info.Translation : FString::Printf(TEXT("%s  \u00B7  %s"), *Info.Translation, *Info.PartOfSpeech);
		}
		AddText(Inner, Sub, 13, WordLibraryStyle::DimColor);

		UHorizontalBox* Pips = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		for (int32 Pip = 0; Pip < ULearnerSubsystem::MaxMastery; ++Pip)
		{
			USizeBox* PipSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			PipSize->SetWidthOverride(14.f);
			PipSize->SetHeightOverride(6.f);
			PipSize->SetContent(LangUI::MakeBox(WidgetTree, Pip < Entry.Mastery ? LangUI::Green : LangUI::CreamEdge, 3.f, FMargin(0.f)));
			if (UHorizontalBoxSlot* PipSlot = Pips->AddChildToHorizontalBox(PipSize))
			{
				PipSlot->SetPadding(FMargin(0.f, 0.f, 4.f, 0.f));
			}
		}
		WordLibraryStyle::AddToPanel(Inner, Pips, FMargin(0.f, 8.f, 0.f, 0.f));

		ULangTextButton* WordCard = WidgetTree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
		WordCard->SetupWithContent(CardLines, Entry.Word);
		{
			const bool bSelected = Entry.Word == SelectedWord;
			const FLinearColor Fill = bSelected ? LangUI::Gold : (bMastered ? LangUI::Card : LangUI::Cream);
			const FLinearColor Edge = (bSelected || bMastered) ? LangUI::GoldEdge : LangUI::CreamEdge;
			FButtonStyle Style = LangUI::Button(Fill, LangUI::Radius(16.f), FMargin(0.f));
			Style.SetNormal(LangUI::Rounded(Fill, LangUI::Radius(16.f), Edge, 3.f));
			Style.SetHovered(LangUI::Rounded(LangUI::Card, LangUI::Radius(16.f), LangUI::GoldEdge, 3.f));
			Style.SetPressed(LangUI::Rounded(LangUI::Gold, LangUI::Radius(16.f), LangUI::GoldEdge, 3.f));
			WordCard->SetStyle(Style);
		}
		TWeakObjectPtr<UWordLibraryWidget> WeakThis(this);
		WordCard->OnTapped = [WeakThis](ULangTextButton* Clicked)
		{
			const FString Word = Clicked->Payload;
			if (UWordLibraryWidget* Self = WeakThis.Get())
			{
				Self->SelectedWord = Word;
				Self->NextTick([WeakThis]() { if (UWordLibraryWidget* S = WeakThis.Get()) S->RefreshList(); });
			}
		};
		USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		CardSize->SetWidthOverride(228.f); // Three per row beside the side panel.
		CardSize->SetContent(WordCard);
		WordLibraryStyle::AddToPanel(Grid, CardSize, FMargin(0.f, 0.f, 12.f, 12.f));
	}
	if (Shown == 0)
	{
		AddText(Body, Words.IsEmpty()
			? TEXT("No words yet. Talk to people on the island: every word they say is added here.")
			: TEXT("No words match this filter."), 15, WordLibraryStyle::DimColor);
	}

	if (!SelectedWord.IsEmpty())
	{
		SidePanelFrame->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		FillSidePanel();
	}

	// Footer: training modes (need at least one trainable word), look-up, close.
	TWeakObjectPtr<UWordLibraryWidget> WeakThis(this);
	if (Trainable > 0)
	{
		AddButton(Footer, TEXT("Multiple choice"), [WeakThis]() { if (auto* S = WeakThis.Get()) S->NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->StartTraining(ETrainingMode::MultipleChoice); }); });
		AddButton(Footer, TEXT("Type the word"), [WeakThis]() { if (auto* S = WeakThis.Get()) S->NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->StartTraining(ETrainingMode::TypedRecall); }); });
		AddButton(Footer, TEXT("Flashcards"), [WeakThis]() { if (auto* S = WeakThis.Get()) S->NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->StartTraining(ETrainingMode::Flashcards); }); });
	}
	else if (!Words.IsEmpty())
	{
		AddText(Body, TEXT("Training needs translations. Tap words in conversation, or use \"Look up missing\" (needs the API)."), 14, WordLibraryStyle::GoldColor, 12.f);
	}
	if (!bLookupRunning && Trainable < Words.Num())
	{
		AddButton(Footer, TEXT("Look up missing"), [WeakThis]() { if (auto* S = WeakThis.Get()) S->LookUpMissing(); }, true);
	}
	// The way out is the most prominent button: gold, like the other "leave this screen" actions.
	ULangTextButton* CloseButton = AddButton(Footer, bOverDialogue ? TEXT("W  Back to conversation") : TEXT("Close"), [WeakThis]()
	{
		UWordLibraryWidget* Self = WeakThis.Get();
		if (Self && Self->OnClose) Self->OnClose();
	}, false, 17);
	LangUI::StyleButton(CloseButton, LangUI::Gold, LangUI::Ink, 999.f, FMargin(22.f, 10.f));
}

bool UWordLibraryWidget::PassesFilter(const FWordBankEntry& Entry) const
{
	switch (Filter)
	{
	case EFilter::Used:        return Entry.bUsedByPlayer;
	case EFilter::Heard:       return Entry.bSeenFromNpc;
	case EFilter::NotMastered: return Entry.Mastery < ULearnerSubsystem::MaxMastery;
	default:                   return true;
	}
}

// ---------------------------------------------------------------------------
// Side panel (selected word)
// ---------------------------------------------------------------------------

void UWordLibraryWidget::RefreshList()
{
	const float Offset = Scroll ? Scroll->GetScrollOffset() : 0.f;
	ShowList();
	if (Scroll)
	{
		Scroll->SetScrollOffset(Offset);
	}
}

void UWordLibraryWidget::FillSidePanel()
{
	SidePanel->ClearChildren();
	ULearnerSubsystem* Learner = GetLearner();
	FWordBankEntry Entry;
	if (!Learner || !Learner->FindEntry(SelectedWord, GetLanguage(), Entry))
	{
		return;
	}
	const ELearningLanguage Language = GetLanguage();
	const FString Word = Entry.Word;
	TWeakObjectPtr<UWordLibraryWidget> WeakThis(this);

	AddText(SidePanel, Word, 30, WordLibraryStyle::TitleColor)->SetFont(LangUI::Font(30, LangUI::EWeight::Black));

	FWordInfo Info;
	const bool bHasInfo = Learner->FindWordInfo(Word, Language, Info);
	if (bHasInfo)
	{
		if (!Info.PartOfSpeech.IsEmpty())
		{
			UBorder* PosPill = LangUI::MakePill(WidgetTree, Info.PartOfSpeech, LangUI::PartOfSpeechBand(Info.PartOfSpeech), FLinearColor::White, 13);
			if (UVerticalBoxSlot* PillSlot = Cast<UVerticalBoxSlot>(SidePanel->AddChild(PosPill)))
			{
				PillSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
				PillSlot->SetHorizontalAlignment(HAlign_Left);
			}
		}
		if (!Info.Translation.IsEmpty()) AddText(SidePanel, FString::Printf(TEXT("= %s"), *Info.Translation), 22, WordLibraryStyle::TitleColor, 10.f);
		if (!Info.Gender.IsEmpty()) AddText(SidePanel, Info.Gender, 15, WordLibraryStyle::BodyColor, 4.f);
		if (!Info.Lemma.IsEmpty() && !Info.Lemma.Equals(Info.Word, ESearchCase::IgnoreCase))
		{
			AddText(SidePanel, FString::Printf(TEXT("Dictionary form: %s"), *Info.Lemma), 15, WordLibraryStyle::BodyColor, 4.f);
		}
		if (!Info.Notes.IsEmpty()) AddText(SidePanel, Info.Notes, 14, WordLibraryStyle::BodyColor, 6.f);
	}
	else
	{
		AddText(SidePanel, TEXT("No details yet."), 15, WordLibraryStyle::DimColor, 10.f);
		AddButton(SidePanel, TEXT("Look up"), [WeakThis, Word, Language]()
		{
			UWordLibraryWidget* Self = WeakThis.Get();
			ULangApiSubsystem* Api = Self ? Self->GetGameInstance()->GetSubsystem<ULangApiSubsystem>() : nullptr;
			if (!Api) return;
			Self->Summary->SetText(FText::FromString(TEXT("Looking up...")));
			Api->GetWordInfo(Language, Word, FString(), [WeakThis, Word, Language](bool bSucceeded, const FWordInfo& LookedUp)
			{
				UWordLibraryWidget* S = WeakThis.Get();
				if (!S) return;
				if (bSucceeded)
				{
					if (ULearnerSubsystem* L = S->GetLearner()) L->StoreWordInfo(Word, Language, LookedUp);
				}
				// Rebuild so the card, the counts and the panel all show the new info (or "No details yet" again).
				S->NextTick([WeakThis]() { if (UWordLibraryWidget* T = WeakThis.Get()) T->RefreshList(); });
			});
		}, true, 15);
	}

	// Every form met, filed under this dictionary form; for verbs, the tenses / moods used and still to try.
	if (Entry.Forms.Num() > 1 || (Entry.Forms.Num() == 1 && Entry.Forms[0] != Entry.Word))
	{
		AddText(SidePanel, FString::Printf(TEXT("Forms met: %s"), *FString::Join(Entry.Forms, TEXT(", "))), 15, WordLibraryStyle::BodyColor, 6.f);
	}
	if (Entry.VerbFormsUsed.Num() > 0)
	{
		AddText(SidePanel, FString::Printf(TEXT("Tenses you've used: %s"), *FString::Join(Entry.VerbFormsUsed, TEXT(", "))), 15, WordLibraryStyle::GoodColor, 6.f);
	}
	TArray<FString> HeardOnly = Entry.VerbFormsHeard.FilterByPredicate([&Entry](const FString& F) { return !Entry.VerbFormsUsed.Contains(F); });
	if (HeardOnly.Num() > 0)
	{
		AddText(SidePanel, FString::Printf(TEXT("Heard, try using it: %s"), *FString::Join(HeardOnly, TEXT(", "))), 15, WordLibraryStyle::GoldColor, 6.f);
	}

	// Mastery: pips plus the record.
	AddText(SidePanel, MasteryText(Entry.Mastery), 15, WordLibraryStyle::GoldColor, 14.f)->SetFont(LangUI::Font(15, LangUI::EWeight::ExtraBold));
	UHorizontalBox* Pips = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	for (int32 Pip = 0; Pip < ULearnerSubsystem::MaxMastery; ++Pip)
	{
		USizeBox* PipSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		PipSize->SetWidthOverride(28.f);
		PipSize->SetHeightOverride(8.f);
		PipSize->SetContent(LangUI::MakeBox(WidgetTree, Pip < Entry.Mastery ? LangUI::Green : LangUI::CreamEdge, 4.f, FMargin(0.f)));
		if (UHorizontalBoxSlot* PipSlot = Pips->AddChildToHorizontalBox(PipSize))
		{
			PipSlot->SetPadding(FMargin(0.f, 0.f, 5.f, 0.f));
		}
	}
	WordLibraryStyle::AddToPanel(SidePanel, Pips, FMargin(0.f, 4.f, 0.f, 0.f));
	AddText(SidePanel, FString::Printf(TEXT("Right %d times, wrong %d times"), Entry.TimesCorrect, Entry.TimesWrong), 13, WordLibraryStyle::DimColor, 6.f);

	TArray<FString> Source;
	if (Entry.bUsedByPlayer) Source.Add(TEXT("You've used this word yourself"));
	if (Entry.bSeenFromNpc) Source.Add(Source.IsEmpty() ? TEXT("Heard from people on the island") : TEXT("heard from people on the island"));
	if (!Source.IsEmpty()) AddText(SidePanel, FString::Join(Source, TEXT(", ")) + TEXT("."), 13, WordLibraryStyle::DimColor, 2.f);

	// Train just this word.
	AddText(SidePanel, TEXT("TRAIN THIS WORD"), 12, WordLibraryStyle::GoldColor, 16.f)->SetFont(LangUI::Font(12, LangUI::EWeight::Black));
	if (bHasInfo && !Info.Translation.IsEmpty())
	{
		UWrapBox* Modes = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
		WordLibraryStyle::AddToPanel(SidePanel, Modes, FMargin(0.f, 2.f, 0.f, 0.f));
		auto AddMode = [this, Modes, WeakThis, Word](const TCHAR* Label, ETrainingMode TrainMode)
		{
			AddButton(Modes, Label, [WeakThis, Word, TrainMode]()
			{
				if (auto* S = WeakThis.Get()) S->NextTick([WeakThis, Word, TrainMode]() { if (auto* T = WeakThis.Get()) T->StartTraining(TrainMode, Word); });
			}, false, 14);
		};
		AddMode(TEXT("Multiple choice"), ETrainingMode::MultipleChoice);
		AddMode(TEXT("Type it"), ETrainingMode::TypedRecall);
		AddMode(TEXT("Flashcard"), ETrainingMode::Flashcards);
	}
	else
	{
		AddText(SidePanel, TEXT("Look it up first: training needs a translation."), 13, WordLibraryStyle::DimColor, 2.f);
	}
}

// ---------------------------------------------------------------------------
// Training
// ---------------------------------------------------------------------------

void UWordLibraryWidget::StartTraining(ETrainingMode InMode, const FString& OnlyWord)
{
	Mode = InMode;
	TrainingWord = OnlyWord;
	Session = GetTrainableWords();
	if (!OnlyWord.IsEmpty())
	{
		Session.RemoveAll([&OnlyWord](const FTrainingItem& Item) { return Item.Entry.Word != OnlyWord; });
	}
	if (Session.IsEmpty())
	{
		ShowList();
		return;
	}

	// Weakest words first; shuffle first so words with equal mastery come up in a different order each time.
	for (int32 i = Session.Num() - 1; i > 0; --i)
	{
		Session.Swap(i, FMath::RandRange(0, i));
	}
	Session.StableSort([](const FTrainingItem& A, const FTrainingItem& B) { return A.Entry.Mastery < B.Entry.Mastery; });
	Session.SetNum(FMath::Min(Session.Num(), ULangGameSettings::Get()->TrainingSessionLength));

	SessionIndex = 0;
	SessionCorrect = 0;
	SessionMastered = 0;
	SessionCoins = 0;
	NextQuestion();
}

void UWordLibraryWidget::NextQuestion()
{
	bAnswered = false;
	bRevealed = false;
	Feedback.Reset();
	Options.Reset();

	if (!Session.IsValidIndex(SessionIndex))
	{
		ShowSummary();
		return;
	}

	// Multiple choice: the right translation plus up to 3 different ones from other words, shuffled once.
	if (Mode == ETrainingMode::MultipleChoice)
	{
		const FString Correct = Session[SessionIndex].Info.Translation;
		Options.Add(Correct);
		TArray<FTrainingItem> Pool = GetTrainableWords();
		for (int32 i = Pool.Num() - 1; i > 0; --i)
		{
			Pool.Swap(i, FMath::RandRange(0, i));
		}
		for (const FTrainingItem& Other : Pool)
		{
			if (Options.Num() >= 4) break;
			if (!Options.Contains(Other.Info.Translation)) Options.Add(Other.Info.Translation);
		}
		for (int32 i = Options.Num() - 1; i > 0; --i)
		{
			Options.Swap(i, FMath::RandRange(0, i));
		}
	}
	ShowQuestion();
}

void UWordLibraryWidget::ShowQuestion()
{
	const FTrainingItem& Item = Session[SessionIndex];
	const TCHAR* ModeName = Mode == ETrainingMode::MultipleChoice ? TEXT("Multiple choice")
		: Mode == ETrainingMode::TypedRecall ? TEXT("Type the word") : TEXT("Flashcards");
	ResetView(ModeName);
	Summary->SetText(FText::FromString(FString::Printf(TEXT("Word %d of %d   -   %d right so far   -   %s"),
		SessionIndex + 1, Session.Num(), SessionCorrect, *MasteryText(Item.Entry.Mastery))));

	TWeakObjectPtr<UWordLibraryWidget> WeakThis(this);

	switch (Mode)
	{
	case ETrainingMode::MultipleChoice:
	{
		AddText(Body, Item.Entry.Word, 34, WordLibraryStyle::TitleColor, 16.f);
		AddText(Body, TEXT("What does it mean?"), 15, WordLibraryStyle::DimColor, 4.f);
		if (!bAnswered)
		{
			for (const FString& Option : Options)
			{
				// Options go in the body (one per line) so long translations have room.
				ULangTextButton* OptionButton = AddButton(Body, Option, [WeakThis, Option]()
				{
					if (auto* S = WeakThis.Get()) S->NextTick([WeakThis, Option]() { if (auto* T = WeakThis.Get()) T->AnswerMultipleChoice(Option); });
				}, false, 18);
				LangUI::StyleButton(OptionButton, LangUI::Card, LangUI::Ink, 16.f, FMargin(18.f, 10.f));
			}
		}
		break;
	}
	case ETrainingMode::TypedRecall:
	{
		AddText(Body, Item.Info.Translation, 30, WordLibraryStyle::TitleColor, 16.f);
		if (!Item.Info.PartOfSpeech.IsEmpty()) AddText(Body, Item.Info.PartOfSpeech, 15, WordLibraryStyle::DimColor, 4.f);
		AddText(Body, FString::Printf(TEXT("Type it in %s:"), *ULanguageLibrary::GetLanguageName(GetLanguage())), 15, WordLibraryStyle::DimColor, 12.f);
		if (!bAnswered)
		{
			AnswerBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass());
			AnswerBox->OnTextCommitted.AddUniqueDynamic(this, &UWordLibraryWidget::OnTypedCommitted);
			WordLibraryStyle::AddToPanel(Body, AnswerBox, FMargin(0.f, 6.f, 200.f, 0.f));
			AddButton(Footer, TEXT("Check"), [WeakThis]()
			{
				if (auto* S = WeakThis.Get()) S->NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->AnswerTyped(); });
			});
			// Focus the box so the player can type straight away (and so J / M type letters instead of opening screens).
			AnswerBox->SetKeyboardFocus();
		}
		break;
	}
	case ETrainingMode::Flashcards:
	{
		AddText(Body, Item.Entry.Word, 34, WordLibraryStyle::TitleColor, 16.f);
		if (bRevealed)
		{
			AddText(Body, FString::Printf(TEXT("= %s"), *Item.Info.Translation), 24, WordLibraryStyle::BodyColor, 10.f);
			if (!Item.Info.PartOfSpeech.IsEmpty()) AddText(Body, Item.Info.PartOfSpeech, 15, WordLibraryStyle::DimColor, 4.f);
			if (!Item.Info.Notes.IsEmpty()) AddText(Body, Item.Info.Notes, 14, WordLibraryStyle::DimColor, 4.f);
			if (!bAnswered)
			{
				AddButton(Footer, TEXT("I knew it"), [WeakThis]() { if (auto* S = WeakThis.Get()) S->NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->AnswerFlashcard(true); }); });
				AddButton(Footer, TEXT("I didn't"), [WeakThis]() { if (auto* S = WeakThis.Get()) S->NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->AnswerFlashcard(false); }); });
			}
		}
		else
		{
			AddText(Body, TEXT("Do you know what it means?"), 15, WordLibraryStyle::DimColor, 4.f);
			AddButton(Footer, TEXT("Show answer"), [WeakThis]()
			{
				if (auto* S = WeakThis.Get())
				{
					S->bRevealed = true;
					S->NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->ShowQuestion(); });
				}
			});
		}
		break;
	}
	}

	if (bAnswered)
	{
		AddText(Body, Feedback, 18, FeedbackColor, 16.f);
		const bool bLast = SessionIndex + 1 >= Session.Num();
		AddButton(Footer, bLast ? TEXT("Finish") : TEXT("Next"), [WeakThis]()
		{
			if (auto* S = WeakThis.Get())
			{
				++S->SessionIndex;
				S->NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->NextQuestion(); });
			}
		});
	}

	AddButton(Footer, TEXT("Stop"), [WeakThis]()
	{
		if (auto* S = WeakThis.Get()) S->NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->ShowList(); });
	}, true);
}

void UWordLibraryWidget::OnTypedCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter && !bAnswered)
	{
		TWeakObjectPtr<UWordLibraryWidget> WeakThis(this);
		NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->AnswerTyped(); });
	}
}

void UWordLibraryWidget::AnswerMultipleChoice(const FString& Chosen)
{
	if (bAnswered) return;
	const FTrainingItem& Item = Session[SessionIndex];
	const bool bCorrect = Chosen == Item.Info.Translation;
	RecordAnswer(bCorrect, false, bCorrect
		? FString::Printf(TEXT("Right!  %s = %s"), *Item.Entry.Word, *Item.Info.Translation)
		: FString::Printf(TEXT("Not quite: %s = %s"), *Item.Entry.Word, *Item.Info.Translation));
}

void UWordLibraryWidget::AnswerTyped()
{
	if (bAnswered || !AnswerBox) return;
	const FTrainingItem& Item = Session[SessionIndex];
	const FString Typed = ULanguageLibrary::NormalizeWord(AnswerBox->GetText().ToString().TrimStartAndEnd());
	if (Typed.IsEmpty()) return;

	// Accept the word as heard/used, or its dictionary form (e.g. "rojo" for "roja").
	TArray<FString> Accepted = { Item.Entry.Word };
	if (!Item.Info.Lemma.IsEmpty()) Accepted.Add(ULanguageLibrary::NormalizeWord(Item.Info.Lemma));

	bool bExact = false;
	bool bAccentsOnly = false;
	for (const FString& Answer : Accepted)
	{
		if (Typed == Answer) bExact = true;
		else if (StripAccents(Typed) == StripAccents(Answer)) bAccentsOnly = true;
	}

	// Missing or wrong accents still count as right, but the player is shown the correct spelling.
	if (bExact)
	{
		RecordAnswer(true, false, FString::Printf(TEXT("Right!  %s"), *Item.Entry.Word));
	}
	else if (bAccentsOnly)
	{
		RecordAnswer(true, false, FString::Printf(TEXT("Right, but watch the accents:  %s"), *Item.Entry.Word));
	}
	else
	{
		RecordAnswer(false, false, FString::Printf(TEXT("Not quite: it's  %s  (you typed \"%s\")"), *Item.Entry.Word, *Typed));
	}
}

void UWordLibraryWidget::AnswerFlashcard(bool bKnewIt)
{
	if (bAnswered) return;
	RecordAnswer(bKnewIt, true, bKnewIt ? TEXT("Nice.") : TEXT("It'll come back around."));
}

void UWordLibraryWidget::RecordAnswer(bool bCorrect, bool bSelfGraded, const FString& InFeedback)
{
	FTrainingItem& Item = Session[SessionIndex];
	ULearnerSubsystem* Learner = GetLearner();
	const int32 Before = Item.Entry.Mastery;
	const int32 Coins = Learner ? Learner->RecordTrainingAnswer(Item.Entry.Word, GetLanguage(), bCorrect, bSelfGraded) : 0;
	if (Learner)
	{
		Learner->FindEntry(Item.Entry.Word, GetLanguage(), Item.Entry); // Refresh mastery for display.
	}

	if (bCorrect) ++SessionCorrect;
	SessionCoins += Coins;
	if (Coins > 0) ++SessionMastered;

	Feedback = InFeedback + FString::Printf(TEXT("\n%s"), *MasteryText(Item.Entry.Mastery));
	if (Coins > 0)
	{
		Feedback += FString::Printf(TEXT("   -   Mastered!  +%d coins"), Coins);
	}
	else if (bSelfGraded && bCorrect && Item.Entry.Mastery == Before && Before < ULearnerSubsystem::MaxMastery)
	{
		Feedback += TEXT("   -   use multiple choice or typing to master it");
	}
	FeedbackColor = bCorrect ? WordLibraryStyle::GoodColor : WordLibraryStyle::BadColor;
	bAnswered = true;
	ShowQuestion();
}

void UWordLibraryWidget::ShowSummary()
{
	ResetView(TEXT("Session complete"));
	Summary->SetText(FText::GetEmpty());
	AddText(Body, FString::Printf(TEXT("%d of %d right"), SessionCorrect, Session.Num()), 28, WordLibraryStyle::TitleColor, 16.f);
	if (SessionMastered > 0)
	{
		AddText(Body, FString::Printf(TEXT("%d word%s mastered   +%d coins"), SessionMastered, SessionMastered == 1 ? TEXT("") : TEXT("s"), SessionCoins), 20, WordLibraryStyle::GoldColor, 10.f);
	}

	const ETrainingMode Again = Mode;
	const FString AgainWord = TrainingWord;
	TWeakObjectPtr<UWordLibraryWidget> WeakThis(this);
	AddButton(Footer, TEXT("Train again"), [WeakThis, Again, AgainWord]()
	{
		if (auto* S = WeakThis.Get()) S->NextTick([WeakThis, Again, AgainWord]() { if (auto* T = WeakThis.Get()) T->StartTraining(Again, AgainWord); });
	});
	AddButton(Footer, TEXT("Back to library"), [WeakThis]()
	{
		if (auto* S = WeakThis.Get()) S->NextTick([WeakThis]() { if (auto* T = WeakThis.Get()) T->ShowList(); });
	});
}

// ---------------------------------------------------------------------------
// Word info lookups
// ---------------------------------------------------------------------------

void UWordLibraryWidget::LookUpMissing()
{
	ULearnerSubsystem* Learner = GetLearner();
	if (!Learner || bLookupRunning) return;

	// One request at a time (a local model handles a queue better than a burst), at most 10 per click.
	TArray<FString> Queue;
	for (const FWordBankEntry& Entry : Learner->GetWordBank(GetLanguage()))
	{
		FWordInfo Info;
		if (!Learner->FindWordInfo(Entry.Word, GetLanguage(), Info) || Info.Translation.IsEmpty())
		{
			Queue.Add(Entry.Word);
			if (Queue.Num() >= 10) break;
		}
	}
	if (Queue.IsEmpty()) return;

	bLookupRunning = true;
	const int32 Total = Queue.Num();
	LookUpNext(MoveTemp(Queue), 0, Total);
}

void UWordLibraryWidget::LookUpNext(TArray<FString> Queue, int32 Done, int32 Total)
{
	ULangApiSubsystem* Api = GetGameInstance()->GetSubsystem<ULangApiSubsystem>();
	if (Queue.IsEmpty() || !Api)
	{
		bLookupRunning = false;
		LookupStatus = FString::Printf(TEXT("Looked up %d word%s."), Done, Done == 1 ? TEXT("") : TEXT("s"));
		ShowList();
		return;
	}

	LookupStatus = FString::Printf(TEXT("Looking up translations... %d of %d"), Done + 1, Total);
	ShowList();

	const FString Word = Queue[0];
	Queue.RemoveAt(0);
	const ELearningLanguage Language = GetLanguage();
	TWeakObjectPtr<UWordLibraryWidget> WeakThis(this);
	Api->GetWordInfo(Language, Word, FString(), [WeakThis, Word, Language, Queue, Done, Total](bool bSucceeded, const FWordInfo& Info)
	{
		UWordLibraryWidget* Self = WeakThis.Get();
		if (!Self) return;
		if (bSucceeded)
		{
			if (ULearnerSubsystem* L = Self->GetLearner()) L->StoreWordInfo(Word, Language, Info);
		}
		Self->LookUpNext(Queue, Done + 1, Total);
	});
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

ULearnerSubsystem* UWordLibraryWidget::GetLearner() const
{
	const UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<ULearnerSubsystem>() : nullptr;
}

ELearningLanguage UWordLibraryWidget::GetLanguage() const
{
	const ULearnerSubsystem* Learner = GetLearner();
	return Learner ? Learner->GetLearningLanguage() : ELearningLanguage::English;
}

TArray<UWordLibraryWidget::FTrainingItem> UWordLibraryWidget::GetTrainableWords() const
{
	TArray<FTrainingItem> Out;
	const ULearnerSubsystem* Learner = GetLearner();
	if (!Learner) return Out;
	for (const FWordBankEntry& Entry : Learner->GetWordBank(GetLanguage()))
	{
		FWordInfo Info;
		if (Learner->FindWordInfo(Entry.Word, GetLanguage(), Info) && !Info.Translation.IsEmpty())
		{
			Out.Add({ Entry, Info });
		}
	}
	return Out;
}

UTextBlock* UWordLibraryWidget::AddText(UPanelWidget* Parent, const FString& Text, int32 FontSize, const FLinearColor& Color, float TopPadding)
{
	UTextBlock* Line = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Line->SetText(FText::FromString(Text));
	Line->SetColorAndOpacity(FSlateColor(Color));
	Line->SetAutoWrapText(true);
	WordLibraryStyle::SetFontSize(Line, FontSize);
	WordLibraryStyle::AddToPanel(Parent, Line, FMargin(0.f, TopPadding, 0.f, 2.f));
	return Line;
}

ULangTextButton* UWordLibraryWidget::AddButton(UPanelWidget* Parent, const FString& Label, TFunction<void()> OnClick, bool bFlat, int32 FontSize)
{
	// Main actions are green pills; "flat" ones (filters, Stop, Close) are the quieter cream-tan.
	ULangTextButton* Result = bFlat
		? LangUI::MakeButton(WidgetTree, Label, LangUI::Tab, LangUI::Ink, FontSize, 999.f, FMargin(16.f, 7.f))
		: LangUI::MakeButton(WidgetTree, Label, LangUI::Green, LangUI::GreenInk, FontSize, 999.f, FMargin(18.f, 9.f));
	Result->OnTapped = [OnClick](ULangTextButton*) { OnClick(); };
	WordLibraryStyle::AddToPanel(Parent, Result, FMargin(0.f, 4.f, 8.f, 4.f));
	return Result;
}

void UWordLibraryWidget::NextTick(TFunction<void()> Fn)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimerForNextTick(MoveTemp(Fn));
	}
}

FString UWordLibraryWidget::MasteryText(int32 Mastery)
{
	return FString::Printf(TEXT("Mastery %d/%d"), Mastery, ULearnerSubsystem::MaxMastery);
}

FString UWordLibraryWidget::StripAccents(const FString& Text)
{
	// Covers the accented letters used in Irish, French, German and Spanish.
	static const TMap<TCHAR, const TCHAR*> Map = {
		{ TEXT('á'), TEXT("a") }, { TEXT('à'), TEXT("a") }, { TEXT('â'), TEXT("a") }, { TEXT('ä'), TEXT("a") },
		{ TEXT('é'), TEXT("e") }, { TEXT('è'), TEXT("e") }, { TEXT('ê'), TEXT("e") }, { TEXT('ë'), TEXT("e") },
		{ TEXT('í'), TEXT("i") }, { TEXT('ì'), TEXT("i") }, { TEXT('î'), TEXT("i") }, { TEXT('ï'), TEXT("i") },
		{ TEXT('ó'), TEXT("o") }, { TEXT('ò'), TEXT("o") }, { TEXT('ô'), TEXT("o") }, { TEXT('ö'), TEXT("o") },
		{ TEXT('ú'), TEXT("u") }, { TEXT('ù'), TEXT("u") }, { TEXT('û'), TEXT("u") }, { TEXT('ü'), TEXT("u") },
		{ TEXT('ñ'), TEXT("n") }, { TEXT('ç'), TEXT("c") }, { TEXT('ÿ'), TEXT("y") }, { TEXT('ß'), TEXT("ss") },
		{ TEXT('œ'), TEXT("oe") }, { TEXT('æ'), TEXT("ae") },
	};
	FString Out;
	for (TCHAR C : ULanguageLibrary::NormalizeWord(Text))
	{
		if (const TCHAR* const* Plain = Map.Find(C)) Out += *Plain;
		else Out.AppendChar(C);
	}
	return Out;
}
