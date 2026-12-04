/*
 * NPCNameplateWidget implementation. See NPCNameplateWidget.h.
 */
#include "NPCNameplateWidget.h"
#include "Character_NPC.h"
#include "LangGameHUD.h"
#include "LangUIStyle.h"
#include "QuestSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"


void UNPCNameplateWidget::SetNPC(ACharacter_NPC* InNPC)
{
	using namespace LangUI;
	NPC = InNPC;
	Refresh();
}

TSharedRef<SWidget> UNPCNameplateWidget::RebuildWidget()
{
	using namespace LangUI;
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	return Super::RebuildWidget();
}

void UNPCNameplateWidget::BuildLayout()
{
	using namespace LangUI;
	SetVisibility(ESlateVisibility::HitTestInvisible);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	WidgetTree->RootWidget = Column;

	// Round marker bubble.
	USizeBox* MarkerSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	MarkerSize->SetWidthOverride(36.f);
	MarkerSize->SetHeightOverride(36.f);
	MarkerBubble = MakeBox(WidgetTree, Gold, 18.f, FMargin(0.f), GoldEdge, 3.f);
	MarkerBubble->SetHorizontalAlignment(HAlign_Center);
	MarkerBubble->SetVerticalAlignment(VAlign_Center);
	MarkerText = MakeText(WidgetTree, TEXT("!"), 20, EWeight::Black);
	MarkerBubble->SetContent(MarkerText);
	MarkerSize->SetContent(MarkerBubble);
	if (UVerticalBoxSlot* MarkerSlot = Column->AddChildToVerticalBox(MarkerSize))
	{
		MarkerSlot->SetHorizontalAlignment(HAlign_Center);
		MarkerSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
	}
	MarkerSize->SetVisibility(ESlateVisibility::Collapsed);

	// Name: large white text with a thick dark outline and a soft shadow, readable against any background.
	NameText = MakeText(WidgetTree, TEXT(""), NameFontSize, EWeight::Black, FLinearColor::White);
	FSlateFontInfo NameFont = NameText->GetFont();
	NameFont.OutlineSettings.OutlineSize = NameOutlineSize;
	NameFont.OutlineSettings.OutlineColor = FLinearColor(FColor(0x2A, 0x1C, 0x10));
	NameFont.OutlineSettings.bSeparateFillAlpha = false;
	NameText->SetFont(NameFont);
	NameText->SetShadowOffset(FVector2D(0.f, 2.f));
	NameText->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.45f));
	if (UVerticalBoxSlot* NameSlot = Column->AddChildToVerticalBox(NameText))
	{
		NameSlot->SetHorizontalAlignment(HAlign_Center);
	}
}

void UNPCNameplateWidget::Refresh()
{
	using namespace LangUI;
	ACharacter_NPC* Owner = NPC.Get();
	if (!Owner || !NameText || !MarkerBubble)
	{
		return;
	}

	// Hidden while talking or in a menu, and when the player is far away.
	bool bShow = true;
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (const ALangGameHUD* HUD = PC ? Cast<ALangGameHUD>(PC->GetHUD()) : nullptr)
	{
		bShow = !HUD->IsWorldUIHidden();
	}
	if (const APawn* Player = PC ? PC->GetPawn() : nullptr)
	{
		bShow = bShow && FVector::Dist(Player->GetActorLocation(), Owner->GetActorLocation()) <= MaxShowDistance;
	}
	SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (!bShow)
	{
		return;
	}

	NameText->SetText(FText::FromString(Owner->DisplayName));

	const UQuestSubsystem* Quests = GetWorld()->GetSubsystem<UQuestSubsystem>();
	const ENPCQuestMarker Marker = Quests ? Quests->GetMarkerFor(Owner) : ENPCQuestMarker::None;
	UWidget* MarkerSize = MarkerBubble->GetParent();
	if (Marker == ENPCQuestMarker::None)
	{
		if (MarkerSize) MarkerSize->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	if (MarkerSize) MarkerSize->SetVisibility(ESlateVisibility::HitTestInvisible);

	FLinearColor Fill = Gold;
	FLinearColor Edge = GoldEdge;
	FLinearColor TextColor = Ink;
	FString Symbol = TEXT("!");
	if (Marker == ENPCQuestMarker::AskMe)
	{
		Fill = NameTag; Edge = Link; TextColor = NameTagInk; Symbol = TEXT("...");
	}
	else if (Marker == ENPCQuestMarker::ReadyToReport)
	{
		Fill = Green; Edge = GreenInk; TextColor = GreenInk; Symbol = TEXT("?");
	}
	MarkerBubble->SetBrush(Rounded(Fill, Radius(18.f), Edge, 3.f));
	MarkerText->SetText(FText::FromString(Symbol));
	MarkerText->SetColorAndOpacity(FSlateColor(TextColor));
}
