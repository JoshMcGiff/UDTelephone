/*
 * HUDOverlayWidget implementation. See HUDOverlayWidget.h for the layout.
 */
#include "HUDOverlayWidget.h"
#include "LangUIStyle.h"
#include "LanguageTypes.h"
#include "LearnerSubsystem.h"
#include "QuestSubsystem.h"
#include "Character_NPC.h"
#include "Character_Player.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"


namespace
{
	constexpr float RefreshInterval = 0.2f;
	constexpr float ToastSeconds = 2.5f;

	UOverlaySlot* Place(UOverlay* Root, UWidget* Child, EHorizontalAlignment H, EVerticalAlignment V, const FMargin& Padding)
	{
		UOverlaySlot* OverlaySlot = Root->AddChildToOverlay(Child);
		OverlaySlot->SetHorizontalAlignment(H);
		OverlaySlot->SetVerticalAlignment(V);
		OverlaySlot->SetPadding(Padding);
		return OverlaySlot;
	}

	void AddToRow(UHorizontalBox* Row, UWidget* Child, float LeftGap)
	{
		if (UHorizontalBoxSlot* RowSlot = Row->AddChildToHorizontalBox(Child))
		{
			RowSlot->SetPadding(FMargin(LeftGap, 0.f, 0.f, 0.f));
			RowSlot->SetVerticalAlignment(VAlign_Center);
		}
	}

	void AddToColumn(UVerticalBox* Column, UWidget* Child, float TopGap, EHorizontalAlignment H = HAlign_Fill)
	{
		if (UVerticalBoxSlot* ColumnSlot = Column->AddChildToVerticalBox(Child))
		{
			ColumnSlot->SetPadding(FMargin(0.f, TopGap, 0.f, 0.f));
			ColumnSlot->SetHorizontalAlignment(H);
		}
	}
}

TSharedRef<SWidget> UHUDOverlayWidget::RebuildWidget()
{
	using namespace LangUI;
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	return Super::RebuildWidget();
}

void UHUDOverlayWidget::BuildLayout()
{
	using namespace LangUI;
	SetVisibility(ESlateVisibility::HitTestInvisible);

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	WidgetTree->RootWidget = Root;

	// ── Status strip (top-left) ───────────────────────────────────────────────
	UBorder* Strip = MakeBox(WidgetTree, Cream, 999.f, FMargin(8.f, 8.f, 16.f, 8.f), CreamEdge, 3.f);
	UHorizontalBox* StripRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Strip->SetContent(StripRow);

	UBorder* LanguagePill = MakePill(WidgetTree, TEXT(""), NameTag, NameTagInk, 16);
	LanguageText = Cast<UTextBlock>(LanguagePill->GetContent());
	AddToRow(StripRow, LanguagePill, 0.f);

	UBorder* PointsPill = MakePill(WidgetTree, TEXT(""), Gold, Ink, 16, EWeight::ExtraBold);
	PointsText = Cast<UTextBlock>(PointsPill->GetContent());
	AddToRow(StripRow, PointsPill, 10.f);

	WordsText = MakeText(WidgetTree, TEXT(""), 16, EWeight::ExtraBold);
	AddToRow(StripRow, WordsText, 14.f);
	CoinsText = MakeText(WidgetTree, TEXT(""), 16, EWeight::ExtraBold);
	AddToRow(StripRow, CoinsText, 14.f);

	Place(Root, Strip, HAlign_Left, VAlign_Top, FMargin(24.f));

	// ── Quest card (top-right) ────────────────────────────────────────────────
	USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	CardSize->SetWidthOverride(340.f);
	QuestCard = MakeBox(WidgetTree, Cream, 22.f, FMargin(18.f, 14.f, 18.f, 16.f), CreamEdge, 3.f);
	QuestBody = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	QuestCard->SetContent(QuestBody);
	CardSize->SetContent(QuestCard);
	Place(Root, CardSize, HAlign_Right, VAlign_Top, FMargin(24.f));
	QuestCard->SetVisibility(ESlateVisibility::Collapsed);

	// ── Pop-up when points or words go up (top-centre) ────────────────────────
	Toast = MakeBox(WidgetTree, Gold, 999.f, FMargin(20.f, 8.f), GoldEdge, 3.f);
	ToastText = MakeText(WidgetTree, TEXT(""), 18, EWeight::Black);
	Toast->SetContent(ToastText);
	Place(Root, Toast, HAlign_Center, VAlign_Top, FMargin(0.f, 150.f, 0.f, 0.f));
	Toast->SetVisibility(ESlateVisibility::Collapsed);

	// ── "E  Talk to <NPC>" (bottom-centre) ────────────────────────────────────
	InteractPrompt = MakeBox(WidgetTree, Cream, 999.f, FMargin(8.f, 8.f, 20.f, 8.f), CreamEdge, 3.f);
	UHorizontalBox* PromptRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	InteractPrompt->SetContent(PromptRow);
	USizeBox* KeySize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	KeySize->SetWidthOverride(36.f);
	KeySize->SetHeightOverride(36.f);
	UBorder* KeyBox = MakeBox(WidgetTree, Ink, 10.f, FMargin(0.f));
	KeyBox->SetHorizontalAlignment(HAlign_Center);
	KeyBox->SetVerticalAlignment(VAlign_Center);
	KeyBox->SetContent(MakeText(WidgetTree, TEXT("E"), 18, EWeight::Black, Cream));
	KeySize->SetContent(KeyBox);
	AddToRow(PromptRow, KeySize, 0.f);
	InteractText = MakeText(WidgetTree, TEXT(""), 18, EWeight::ExtraBold);
	AddToRow(PromptRow, InteractText, 12.f);
	Place(Root, InteractPrompt, HAlign_Center, VAlign_Bottom, FMargin(0.f, 0.f, 0.f, 140.f));
	InteractPrompt->SetVisibility(ESlateVisibility::Collapsed);

	// ── Key hints (bottom-right) ──────────────────────────────────────────────
	UHorizontalBox* Keys = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddToRow(Keys, MakeKeyBadge(WidgetTree, TEXT("J"), TEXT("Journal")), 0.f);
	AddToRow(Keys, MakeKeyBadge(WidgetTree, TEXT("M"), TEXT("Menu")), 10.f);
	Place(Root, Keys, HAlign_Right, VAlign_Bottom, FMargin(24.f));
}

void UHUDOverlayWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	using namespace LangUI;
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (ToastTimeLeft > 0.f)
	{
		ToastTimeLeft -= InDeltaTime;
		if (Toast)
		{
			// Fade out over the last half second.
			Toast->SetRenderOpacity(FMath::Clamp(ToastTimeLeft / 0.5f, 0.f, 1.f));
			if (ToastTimeLeft <= 0.f)
			{
				Toast->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}

	RefreshTimer -= InDeltaTime;
	if (RefreshTimer <= 0.f)
	{
		RefreshTimer = RefreshInterval;
		Refresh();
	}
}

void UHUDOverlayWidget::ShowToast(const FString& Text)
{
	using namespace LangUI;
	if (!Toast || !ToastText)
	{
		return;
	}
	ToastText->SetText(FText::FromString(Text));
	Toast->SetRenderOpacity(1.f);
	Toast->SetVisibility(ESlateVisibility::HitTestInvisible);
	ToastTimeLeft = ToastSeconds;
}

void UHUDOverlayWidget::Refresh()
{
	using namespace LangUI;
	const UGameInstance* GI = GetGameInstance();
	const ULearnerSubsystem* Learner = GI ? GI->GetSubsystem<ULearnerSubsystem>() : nullptr;
	if (!Learner || !LanguageText)
	{
		return;
	}

	const int32 Points = Learner->GetPoints();
	const int32 Words = Learner->GetWordCount();
	LanguageText->SetText(FText::FromString(ULanguageLibrary::GetLanguageNativeName(Learner->GetLearningLanguage())));
	PointsText->SetText(FText::FromString(FString::Printf(TEXT("%d points"), Points)));
	WordsText->SetText(FText::FromString(FString::Printf(TEXT("%d words"), Words)));
	CoinsText->SetText(FText::FromString(FString::Printf(TEXT("%d coins"), Learner->GetCoins())));

	// Pop-up for gains (not on the first read, and not for drops such as a reset or a language switch).
	if (LastPoints >= 0)
	{
		const int32 GainedPoints = Points - LastPoints;
		const int32 GainedWords = Words - LastWords;
		TArray<FString> Parts;
		if (GainedPoints > 0) Parts.Add(FString::Printf(TEXT("+%d points"), GainedPoints));
		if (GainedWords == 1) Parts.Add(TEXT("1 new word"));
		if (GainedWords > 1) Parts.Add(FString::Printf(TEXT("%d new words"), GainedWords));
		if (Parts.Num() > 0)
		{
			ShowToast(FString::Join(Parts, TEXT("  ·  ")));
		}
	}
	LastPoints = Points;
	LastWords = Words;

	RefreshQuestCard();

	// Interact prompt: the NPC that E would talk to right now.
	const APlayerController* PC = GetOwningPlayer();
	const ACharacter_Player* Player = PC ? Cast<ACharacter_Player>(PC->GetPawn()) : nullptr;
	const ACharacter_NPC* Target = Player ? Player->FindInteractTarget() : nullptr;
	if (InteractPrompt)
	{
		if (Target)
		{
			InteractText->SetText(FText::FromString(FString::Printf(TEXT("Talk to %s"), *Target->DisplayName)));
			InteractPrompt->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			InteractPrompt->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UHUDOverlayWidget::RefreshQuestCard()
{
	using namespace LangUI;
	const UWorld* World = GetWorld();
	const UQuestSubsystem* Quests = World ? World->GetSubsystem<UQuestSubsystem>() : nullptr;
	if (!Quests || !QuestCard || !QuestBody)
	{
		return;
	}

	// The current quest is the newest active one (with guided quests there's only ever one).
	FNPCQuest Quest;
	const bool bHasQuest = Quests->GetCurrentQuest(Quest);
	const bool bFinding = !bHasQuest && Quests->IsFindingNextQuest();
	const int32 ActiveCount = Quests->GetActiveQuests().Num();

	// Rebuild only when something shown on the card changes.
	const FString Signature = bHasQuest
		? FString::Printf(TEXT("%d:%d:%d:%d"), Quest.QuestId, static_cast<int32>(Quest.State), Quest.bOffered ? 1 : 0, ActiveCount)
		: (bFinding ? TEXT("finding") : TEXT("none"));
	if (Signature == QuestSignature)
	{
		return;
	}
	QuestSignature = Signature;

	QuestBody->ClearChildren();
	if (!bHasQuest && !bFinding)
	{
		QuestCard->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	QuestCard->SetVisibility(ESlateVisibility::HitTestInvisible);

	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* Label = MakeText(WidgetTree, TEXT("CURRENT QUEST"), 14, EWeight::Black, InkLabel);
	if (UHorizontalBoxSlot* LabelSlot = Header->AddChildToHorizontalBox(Label))
	{
		LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}
	if (ActiveCount > 1)
	{
		AddToRow(Header, MakePill(WidgetTree, FString::Printf(TEXT("+%d more in journal"), ActiveCount - 1), Tab, Ink, 13, EWeight::ExtraBold), 8.f);
	}
	AddToColumn(QuestBody, Header, 0.f);

	if (bFinding)
	{
		UTextBlock* Finding = MakeText(WidgetTree, TEXT("Finding your next quest..."), 16, EWeight::Bold, InkSoft);
		AddToColumn(QuestBody, Finding, 10.f);
		return;
	}

	// Only the step the player is on: get the quest from the giver, ask the target, or report back.
	const int32 CurrentStep = !Quest.bOffered ? 0 : (Quest.State == ENPCQuestState::Assigned ? 1 : 2);
	const FString TopicText = Quest.Topic.Topic.IsEmpty() ? FString() : FString::Printf(TEXT(" about %s"), *Quest.Topic.Topic);
	FString PillLabel;
	FString Instruction;
	FLinearColor PillFill = NameTag;
	FLinearColor PillInk = NameTagInk;
	switch (CurrentStep)
	{
	case 0:
		PillLabel = TEXT("Talk to");
		Instruction = FString::Printf(TEXT("%s for a quest"), *Quest.GiverName);
		PillFill = Gold;
		PillInk = Ink;
		break;
	case 1:
		PillLabel = TEXT("Ask");
		Instruction = Quest.TargetName + TopicText;
		break;
	default:
		PillLabel = TEXT("Report");
		Instruction = FString::Printf(TEXT("Tell %s what you learned"), *Quest.GiverName);
		PillFill = Green;
		PillInk = GreenInk;
		break;
	}

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UHorizontalBoxSlot* PillSlot = Row->AddChildToHorizontalBox(MakePill(WidgetTree, PillLabel, PillFill, PillInk, 14)))
	{
		PillSlot->SetVerticalAlignment(VAlign_Top);
	}
	UTextBlock* Text = MakeText(WidgetTree, Instruction, 17, EWeight::Black);
	Text->SetAutoWrapText(true);
	if (UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(Text))
	{
		TextSlot->SetPadding(FMargin(8.f, 1.f, 0.f, 0.f));
		TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); // Lets long names / topics wrap.
		TextSlot->SetVerticalAlignment(VAlign_Center);
	}
	AddToColumn(QuestBody, Row, 10.f);
}
