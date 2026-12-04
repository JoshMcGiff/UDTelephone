/*
 * QuestJournalWidget implementation. See QuestJournalWidget.h.
 *
 * Layout: dimmed full-screen Border -> centred SizeBox (fixed size) -> cream rounded card -> VerticalBox:
 *   header row (title, summary, close hint), then a row: tab column | quest cards (ScrollBox) | conversation (ScrollBox).
 * ShowList refills the tabs and the cards; ShowLog refills the conversation (and calls ShowList for the highlight).
 */
#include "QuestJournalWidget.h"
#include "LangTextButton.h"
#include "LangUIStyle.h"
#include "QuestSubsystem.h"
#include "LearnerSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "TimerManager.h"


namespace
{
	const UQuestSubsystem* GetQuests(const UUserWidget* Widget)
	{
		return Widget->GetWorld() ? Widget->GetWorld()->GetSubsystem<UQuestSubsystem>() : nullptr;
	}

	void AddToJournalRow(UHorizontalBox* Row, UWidget* Child, float LeftGap, bool bFill = false)
	{
		if (UHorizontalBoxSlot* RowSlot = Row->AddChildToHorizontalBox(Child))
		{
			RowSlot->SetPadding(FMargin(LeftGap, 0.f, 0.f, 0.f));
			RowSlot->SetVerticalAlignment(VAlign_Center);
			if (bFill)
			{
				RowSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			}
		}
	}
}

TSharedRef<SWidget> UQuestJournalWidget::RebuildWidget()
{
	using namespace LangUI;
	// Same pattern as ULanguageSelectWidget: fill the empty WidgetTree before Unreal builds the Slate version.
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	return Super::RebuildWidget();
}

void UQuestJournalWidget::BuildLayout()
{
	using namespace LangUI;
	UBorder* Background = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Background->SetBrushColor(Backdrop);
	Background->SetHorizontalAlignment(HAlign_Center);
	Background->SetVerticalAlignment(VAlign_Center);
	WidgetTree->RootWidget = Background;

	// Fixed size so long objectives and log lines wrap instead of stretching across the screen.
	USizeBox* Frame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Frame->SetWidthOverride(1080.f);	
	Frame->SetHeightOverride(620.f);
	Background->SetContent(Frame);

	UBorder* Notebook = MakeBox(WidgetTree, Cream, 28.f, FMargin(26.f, 22.f), CreamEdge, 4.f);
	Frame->SetContent(Notebook);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Notebook->SetContent(Column);

	// ── Header: title + summary on the left, close hint (also a button) on the right ──
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToJournalRow(Header, MakeText(WidgetTree, TEXT("Journal"), 28, EWeight::Black), 0.f);
	Summary = MakeText(WidgetTree, TEXT(""), 14, EWeight::Bold, InkSoft);
	AddToJournalRow(Header, Summary, 16.f, true);

	ULangTextButton* Close = MakeButton(WidgetTree, TEXT("J  Close"), Tab, Ink, 15, 999.f, FMargin(16.f, 7.f));
	TWeakObjectPtr<UQuestJournalWidget> WeakThis(this);
	Close->OnTapped = [WeakThis](ULangTextButton*)
	{
		UQuestJournalWidget* Self = WeakThis.Get();
		if (Self && Self->OnClose)
		{
			Self->OnClose();
		}
	};
	AddToJournalRow(Header, Close, 12.f);
	if (UVerticalBoxSlot* HeaderSlot = Column->AddChildToVerticalBox(Header))
	{
		HeaderSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
	}

	// ── Body: quest list | conversation ──
	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* BodySlot = Column->AddChildToVerticalBox(Body))
	{
		BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	// Tab column, on a tan strip like the notebook's spine.
	USizeBox* TabsSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	TabsSize->SetWidthOverride(190.f);
	UBorder* TabStrip = MakeBox(WidgetTree, Tab, 18.f, FMargin(10.f, 12.f));
	Tabs = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	TabStrip->SetContent(Tabs);
	TabsSize->SetContent(TabStrip);
	if (UHorizontalBoxSlot* TabsSlot = Body->AddChildToHorizontalBox(TabsSize))
	{
		TabsSlot->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
		TabsSlot->SetVerticalAlignment(VAlign_Fill);
	}

	USizeBox* ListSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	ListSize->SetWidthOverride(390.f);
	Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	List = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	if (UScrollBoxSlot* ListSlot = Cast<UScrollBoxSlot>(Scroll->AddChild(List)))
	{
		ListSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	}
	ListSize->SetContent(Scroll);
	if (UHorizontalBoxSlot* ListSlot = Body->AddChildToHorizontalBox(ListSize))
	{
		ListSlot->SetVerticalAlignment(VAlign_Fill);
	}

	// Divider between the pages.
	USizeBox* Divider = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Divider->SetWidthOverride(3.f);
	Divider->SetContent(MakeBox(WidgetTree, CreamEdge, 2.f, FMargin(0.f)));
	if (UHorizontalBoxSlot* DividerSlot = Body->AddChildToHorizontalBox(Divider))
	{
		DividerSlot->SetPadding(FMargin(8.f, 4.f, 20.f, 4.f));
		DividerSlot->SetVerticalAlignment(VAlign_Fill);
	}

	LogScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	LogList = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	LogScroll->AddChild(LogList);
	if (UHorizontalBoxSlot* LogSlot = Body->AddChildToHorizontalBox(LogScroll))
	{
		LogSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LogSlot->SetVerticalAlignment(VAlign_Fill);
	}
}

void UQuestJournalWidget::Refresh()
{
	using namespace LangUI;
	if (!List)
	{
		return; // Not built yet; Refresh is called again after AddToViewport.
	}

	const UGameInstance* GI = GetGameInstance();
	if (const ULearnerSubsystem* Learner = GI ? GI->GetSubsystem<ULearnerSubsystem>() : nullptr)
	{
		if (Summary)
		{
			Summary->SetText(FText::FromString(FString::Printf(TEXT("%s  ·  %d points  ·  %d words  ·  %d coins"),
				*ULanguageLibrary::GetLanguageNativeName(Learner->GetLearningLanguage()), Learner->GetPoints(), Learner->GetWordCount(),
				Learner->GetCoins())));
		}
	}

	// Keep the selected quest if it's still on the active tab; otherwise select that tab's first quest.
	const TArray<FNPCQuest> OnTab = GetTabQuests(ActiveTab);
	if (!OnTab.ContainsByPredicate([this](const FNPCQuest& Q) { return Q.QuestId == OpenQuestId; }))
	{
		OpenQuestId = OnTab.IsEmpty() ? INDEX_NONE : OnTab[0].QuestId;
	}
	ShowLog(OpenQuestId); // Also refills the tabs and cards, so the selected card is highlighted.
}

// ---------------------------------------------------------------------------
// Left pane: quest cards
// ---------------------------------------------------------------------------

TArray<FNPCQuest> UQuestJournalWidget::GetTabQuests(ETab InTab) const
{
	using namespace LangUI;
	const UQuestSubsystem* Quests = GetQuests(this);
	if (!Quests)
	{
		return {};
	}
	switch (InTab)
	{
	case ETab::Completed: return Quests->GetCompletedQuests();
	case ETab::Paused:    return Quests->GetPausedQuests();
	default:              return Quests->GetActiveQuests();
	}
}

void UQuestJournalWidget::SelectTab(ETab InTab)
{
	using namespace LangUI;
	ActiveTab = InTab;
	const TArray<FNPCQuest> OnTab = GetTabQuests(InTab);
	ShowLog(OnTab.IsEmpty() ? INDEX_NONE : OnTab[0].QuestId);
}

void UQuestJournalWidget::ShowList()
{
	using namespace LangUI;
	List->ClearChildren();
	Tabs->ClearChildren();

	// ── Tabs, with counts ──
	struct FTabInfo { ETab Which; const TCHAR* Label; };
	const FTabInfo TabInfos[] = { { ETab::InProgress, TEXT("In progress") }, { ETab::Completed, TEXT("Completed") }, { ETab::Paused, TEXT("Paused") } };
	TWeakObjectPtr<UQuestJournalWidget> WeakThis(this);
	for (const FTabInfo& Info : TabInfos)
	{
		const bool bActive = Info.Which == ActiveTab;
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddToJournalRow(Row, MakeText(WidgetTree, Info.Label, 16, bActive ? EWeight::Black : EWeight::ExtraBold, Info.Which == ETab::Paused ? InkSoft : Ink), 0.f, true);
		AddToJournalRow(Row, MakePill(WidgetTree, FString::FromInt(GetTabQuests(Info.Which).Num()), Cream, Ink, 13, EWeight::ExtraBold), 6.f);

		ULangTextButton* TabButton = WidgetTree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
		TabButton->SetupWithContent(Row, FString());
		TabButton->SetStyle(LangUI::Button(bActive ? Gold : Tab, Radius(16.f), FMargin(14.f, 10.f)));
		const ETab Target = Info.Which;
		TabButton->OnTapped = [WeakThis, Target](ULangTextButton*)
		{
			// Next tick: SelectTab rebuilds the tab column, which contains this button.
			UQuestJournalWidget* Self = WeakThis.Get();
			if (Self && Self->GetWorld())
			{
				Self->GetWorld()->GetTimerManager().SetTimerForNextTick([WeakThis, Target]()
				{
					if (UQuestJournalWidget* S = WeakThis.Get()) S->SelectTab(Target);
				});
			}
		};
		if (UVerticalBoxSlot* TabSlot = Tabs->AddChildToVerticalBox(TabButton))
		{
			TabSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		}
		if (Info.Which == ETab::Paused)
		{
			UTextBlock* Note = MakeText(WidgetTree, TEXT("Quests from other languages"), 12, EWeight::Bold, InkSoft);
			Note->SetAutoWrapText(true);
			if (UVerticalBoxSlot* NoteSlot = Tabs->AddChildToVerticalBox(Note))
			{
				NoteSlot->SetPadding(FMargin(14.f, 0.f, 4.f, 0.f));
			}
		}
	}

	// ── The active tab's cards ──
	const TArray<FNPCQuest> OnTab = GetTabQuests(ActiveTab);
	switch (ActiveTab)
	{
	case ETab::InProgress:
		AddSectionHeader(TEXT("IN PROGRESS"));
		if (OnTab.IsEmpty())
		{
			AddLine(TEXT("No quests right now. Talk to someone with a ! over their head (E) to get one."), 15, InkSoft, 4.f);
		}
		for (const FNPCQuest& Q : OnTab)
		{
			if (Q.State == ENPCQuestState::Assigned)
			{
				AddQuestEntry(Q, TEXT("Next"), FString::Printf(TEXT("Ask %s"), *Q.TargetName), NameTag, NameTagInk);
			}
			else
			{
				AddQuestEntry(Q, TEXT("Report"), FString::Printf(TEXT("Tell %s what you learned"), *Q.GiverName), Green, GreenInk);
			}
		}
		break;
	case ETab::Completed:
		AddSectionHeader(TEXT("COMPLETED"));
		if (OnTab.IsEmpty())
		{
			AddLine(TEXT("Nothing completed yet."), 15, InkSoft, 4.f);
		}
		for (const FNPCQuest& Q : OnTab)
		{
			AddQuestEntry(Q, TEXT("Done"), FString::Printf(TEXT("%s, for %s"), *ULanguageLibrary::GetLanguageName(Q.Language), *Q.GiverName), Gold, Ink);
		}
		break;
	case ETab::Paused:
		AddSectionHeader(TEXT("PAUSED"));
		if (OnTab.IsEmpty())
		{
			AddLine(TEXT("No paused quests. Quests you start in another language wait here."), 15, InkSoft, 4.f);
		}
		for (const FNPCQuest& Q : OnTab)
		{
			AddQuestEntry(Q, TEXT("Paused"), FString::Printf(TEXT("Switch back to %s to continue"), *ULanguageLibrary::GetLanguageName(Q.Language)), Tab, InkSoft);
		}
		break;
	}
}

void UQuestJournalWidget::AddQuestEntry(const FNPCQuest& Quest, const FString& StepLabel, const FString& StepText, const FLinearColor& StepColor, const FLinearColor& StepInk)
{
	using namespace LangUI;
	const bool bSelected = Quest.QuestId == OpenQuestId;

	UVerticalBox* Lines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());

	// Title (the topic, in the learning language) and the reward.
	UHorizontalBox* TitleRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Title = MakeText(WidgetTree, Quest.Topic.Topic.IsEmpty() ? Quest.Objective : Quest.Topic.Topic, 18, EWeight::Black);
	Title->SetAutoWrapText(true);
	AddToJournalRow(TitleRow, Title, 0.f, true);
	const FString Reward = Quest.IsActive()
		? FString::Printf(TEXT("+%d coins"), UQuestSubsystem::GetCoinReward(Quest))
		: FString::Printf(TEXT("+%d coins paid"), Quest.CoinsAwarded);
	AddToJournalRow(TitleRow, MakeText(WidgetTree, Reward, 13, EWeight::ExtraBold, InkLabel), 8.f);
	Lines->AddChildToVerticalBox(TitleRow);

	if (!Quest.Topic.Topic.IsEmpty() && !Quest.Objective.IsEmpty())
	{
		AddLine(Quest.Objective, 14, InkSoft, 0.f, Lines);
	}

	UHorizontalBox* StepRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToJournalRow(StepRow, MakePill(WidgetTree, StepLabel, StepColor, StepInk, 13), 0.f);
	UTextBlock* Step = MakeText(WidgetTree, StepText, 15, EWeight::ExtraBold);
	Step->SetAutoWrapText(true);
	AddToJournalRow(StepRow, Step, 8.f, true);
	if (UVerticalBoxSlot* StepSlot = Lines->AddChildToVerticalBox(StepRow))
	{
		StepSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	}

	// The card is a button, so the whole card highlights on hover and is clickable.
	ULangTextButton* Entry = WidgetTree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
	Entry->SetupWithContent(Lines, FString::FromInt(Quest.QuestId));
	{
		const FLinearColor Fill = bSelected ? LangUI::Card : Cream;
		const FLinearColor Edge = bSelected ? GoldEdge : CreamEdge;
		FButtonStyle Style = LangUI::Button(Fill, Radius(18.f), FMargin(16.f, 12.f));
		Style.SetNormal(Rounded(Fill, Radius(18.f), Edge, 3.f));
		Style.SetHovered(Rounded(FMath::Lerp(Fill, LangUI::Card, 0.6f), Radius(18.f), GoldEdge, 3.f));
		Style.SetPressed(Rounded(FMath::Lerp(Fill, Gold, 0.4f), Radius(18.f), GoldEdge, 3.f));
		Entry->SetStyle(Style);
	}
	TWeakObjectPtr<UQuestJournalWidget> WeakThis(this);
	const int32 QuestId = Quest.QuestId;
	Entry->OnTapped = [WeakThis, QuestId](ULangTextButton*)
	{
		// Switch on the next tick: ShowLog refills the list, which contains the button being clicked.
		UQuestJournalWidget* Self = WeakThis.Get();
		if (Self && Self->GetWorld())
		{
			Self->GetWorld()->GetTimerManager().SetTimerForNextTick([WeakThis, QuestId]()
			{
				if (UQuestJournalWidget* S = WeakThis.Get()) S->ShowLog(QuestId);
			});
		}
	};
	if (UVerticalBoxSlot* EntrySlot = List->AddChildToVerticalBox(Entry))
	{
		EntrySlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		EntrySlot->SetHorizontalAlignment(HAlign_Fill);
	}
}

// ---------------------------------------------------------------------------
// Right pane: conversation
// ---------------------------------------------------------------------------

void UQuestJournalWidget::ShowLog(int32 QuestId)
{
	using namespace LangUI;
	OpenQuestId = QuestId;
	ShowList(); // Re-highlight the selected card.

	LogList->ClearChildren();
	LogScroll->ScrollToStart();

	const UQuestSubsystem* Quests = GetQuests(this);
	FNPCQuest Quest;
	if (QuestId == INDEX_NONE || !Quests || !Quests->GetQuest(QuestId, Quest))
	{
		OpenQuestId = INDEX_NONE;
		AddLine(TEXT("Pick a quest to see its conversation."), 15, InkSoft, 0.f, LogList);
		return;
	}

	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToJournalRow(Header, MakeText(WidgetTree, TEXT("CONVERSATION"), 14, EWeight::Black, InkLabel), 0.f, true);
	AddToJournalRow(Header, MakeText(WidgetTree, Quest.IsActive()
		? FString::Printf(TEXT("%d points earned so far"), Quest.PointsEarned)
		: FString::Printf(TEXT("Completed: +%d points, +%d coins"), Quest.PointsEarned, Quest.CoinsAwarded), 13, EWeight::ExtraBold, InkSoft), 8.f);
	LogList->AddChildToVerticalBox(Header);

	if (Quest.DialogueLog.IsEmpty())
	{
		AddLine(TEXT("No conversation recorded for this quest yet."), 15, InkSoft, 12.f, LogList);
		return;
	}
	for (const FQuestLogEntry& Entry : Quest.DialogueLog)
	{
		// Chat bubbles: the NPC on the left (cream), the player on the right (blue).
		const bool bPlayer = Entry.bFromPlayer;
		UBorder* Bubble = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Bubble->SetBrush(Rounded(bPlayer ? PlayerBubble : Tab, bPlayer ? FVector4(16.f, 16.f, 4.f, 16.f) : FVector4(16.f, 16.f, 16.f, 4.f)));
		Bubble->SetBrushColor(FLinearColor::White);
		Bubble->SetPadding(FMargin(14.f, 8.f, 14.f, 10.f));
		UVerticalBox* BubbleLines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		BubbleLines->AddChildToVerticalBox(MakeText(WidgetTree, bPlayer ? TEXT("You") : Entry.Speaker, 12, EWeight::Black, Link));
		UTextBlock* Said = MakeText(WidgetTree, Entry.Text, 15, EWeight::Bold);
		Said->SetAutoWrapText(true);
		BubbleLines->AddChildToVerticalBox(Said);
		Bubble->SetContent(BubbleLines);

		// Cap the width so bubbles read as chat, not full-width paragraphs.
		USizeBox* BubbleSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		BubbleSize->SetMaxDesiredWidth(420.f);
		BubbleSize->SetContent(Bubble);
		if (UVerticalBoxSlot* BubbleSlot = LogList->AddChildToVerticalBox(BubbleSize))
		{
			BubbleSlot->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
			BubbleSlot->SetHorizontalAlignment(bPlayer ? HAlign_Right : HAlign_Left);
		}
	}
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

UTextBlock* UQuestJournalWidget::AddLine(const FString& Text, int32 FontSize, const FLinearColor& Color, float TopPadding, UVerticalBox* Parent)
{
	using namespace LangUI;
	UVerticalBox* Target = Parent ? Parent : List.Get();
	UTextBlock* Line = MakeText(WidgetTree, Text, FontSize, EWeight::Bold, Color);
	Line->SetAutoWrapText(true);
	if (UVerticalBoxSlot* LineSlot = Target->AddChildToVerticalBox(Line))
	{
		LineSlot->SetPadding(FMargin(0.f, TopPadding, 0.f, 2.f));
	}
	return Line;
}

void UQuestJournalWidget::AddSectionHeader(const FString& Text)
{
	using namespace LangUI;
	AddLine(Text, 14, InkLabel, List->GetChildrenCount() > 0 ? 20.f : 0.f)->SetFont(Font(14, EWeight::Black));
}
