/*
 * GameMenuWidget implementation. See GameMenuWidget.h.
 */
#include "GameMenuWidget.h"
#include "LangTextButton.h"
#include "LangUIStyle.h"
#include "LanguageTypes.h"
#include "LearnerSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"

TSharedRef<SWidget> UGameMenuWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	return Super::RebuildWidget();
}

void UGameMenuWidget::BuildLayout()
{
	using namespace LangUI;

	UBorder* Background = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Background->SetBrushColor(Backdrop);
	Background->SetHorizontalAlignment(HAlign_Center);
	Background->SetVerticalAlignment(VAlign_Center);
	WidgetTree->RootWidget = Background;

	USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	CardSize->SetWidthOverride(460.f);
	UBorder* MenuCard = MakeBox(WidgetTree, Cream, 28.f, FMargin(30.f, 28.f, 30.f, 26.f), CreamEdge, 4.f);
	CardSize->SetContent(MenuCard);
	Background->SetContent(CardSize);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	MenuCard->SetContent(Column);

	if (UVerticalBoxSlot* TitleSlot = Column->AddChildToVerticalBox(MakeText(WidgetTree, TEXT("Menu"), 30, EWeight::Black)))
	{
		TitleSlot->SetHorizontalAlignment(HAlign_Center);
	}

	// Current language and progress, as a reminder of what "Change language" would switch away from.
	const UGameInstance* GI = GetGameInstance();
	if (const ULearnerSubsystem* Learner = GI ? GI->GetSubsystem<ULearnerSubsystem>() : nullptr)
	{
		UHorizontalBox* Status = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		auto AddPill = [Status](UBorder* Pill, float Gap)
		{
			if (UHorizontalBoxSlot* PillSlot = Status->AddChildToHorizontalBox(Pill))
			{
				PillSlot->SetPadding(FMargin(Gap, 0.f, 0.f, 0.f));
			}
		};
		AddPill(MakePill(WidgetTree, ULanguageLibrary::GetLanguageNativeName(Learner->GetLearningLanguage()), NameTag, NameTagInk, 14), 0.f);
		AddPill(MakePill(WidgetTree, FString::Printf(TEXT("%d points"), Learner->GetPoints()), Gold, Ink, 14, EWeight::ExtraBold), 8.f);
		AddPill(MakePill(WidgetTree, FString::Printf(TEXT("%d words"), Learner->GetWordCount()), Tab, Ink, 14, EWeight::ExtraBold), 8.f);
		AddPill(MakePill(WidgetTree, FString::Printf(TEXT("%d coins"), Learner->GetCoins()), Tab, Ink, 14, EWeight::ExtraBold), 8.f);
		if (UVerticalBoxSlot* StatusSlot = Column->AddChildToVerticalBox(Status))
		{
			StatusSlot->SetPadding(FMargin(0.f, 10.f, 0.f, 14.f));
			StatusSlot->SetHorizontalAlignment(HAlign_Center);
		}
	}

	// The callbacks are looked up at click time (not copied now), so the HUD can assign them in any order.
	TWeakObjectPtr<UGameMenuWidget> WeakThis(this);
	AddButton(Column, TEXT("Resume"), TEXT("M"), true, [WeakThis]()
	{
		UGameMenuWidget* Self = WeakThis.Get();
		if (Self && Self->OnResume) Self->OnResume();
	});
	AddButton(Column, TEXT("Quest journal"), TEXT("J"), false, [WeakThis]()
	{
		UGameMenuWidget* Self = WeakThis.Get();
		if (Self && Self->OnOpenJournal) Self->OnOpenJournal();
	});
	AddButton(Column, TEXT("Word library"), FString(), false, [WeakThis]()
	{
		UGameMenuWidget* Self = WeakThis.Get();
		if (Self && Self->OnOpenLibrary) Self->OnOpenLibrary();
	});
	AddButton(Column, TEXT("Change language"), FString(), false, [WeakThis]()
	{
		UGameMenuWidget* Self = WeakThis.Get();
		if (Self && Self->OnChangeLanguage) Self->OnChangeLanguage();
	});

	// Set apart and outlined in red: it erases the save.
	ResetButton = WidgetTree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
	ResetButton->Setup(WidgetTree, TEXT("Reset progress"), FString(), 16);
	ResetButton->GetLabel()->SetFont(Font(16, EWeight::ExtraBold));
	ResetButton->GetLabel()->SetColorAndOpacity(FSlateColor(Danger));
	{
		const FMargin ResetPadding(18.f, 11.f);
		FButtonStyle Style = LangUI::Button(Cream, Radius(18.f), ResetPadding);
		Style.SetNormal(Rounded(Cream, Radius(18.f), DangerEdge, 3.f));
		Style.SetHovered(Rounded(FMath::Lerp(Cream, DangerEdge, 0.25f), Radius(18.f), DangerEdge, 3.f));
		Style.SetPressed(Rounded(FMath::Lerp(Cream, DangerEdge, 0.45f), Radius(18.f), DangerEdge, 3.f));
		ResetButton->SetStyle(Style);
	}
	ResetButton->OnTapped = [WeakThis](ULangTextButton*)
	{
		if (UGameMenuWidget* Self = WeakThis.Get()) Self->HandleReset();
	};
	if (UVerticalBoxSlot* ResetSlot = Column->AddChildToVerticalBox(ResetButton))
	{
		ResetSlot->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
		ResetSlot->SetHorizontalAlignment(HAlign_Fill);
	}

	// The paper this game accompanies.
	if (UVerticalBoxSlot* CreditSlot = Column->AddChildToVerticalBox(MakeCredits(WidgetTree, InkSoft, 400.f)))
	{
		CreditSlot->SetPadding(FMargin(0.f, 20.f, 0.f, 0.f));
		CreditSlot->SetHorizontalAlignment(HAlign_Center);
	}
}

ULangTextButton* UGameMenuWidget::AddButton(UVerticalBox* Column, const FString& Label, const FString& KeyHint, bool bPrimary, TFunction<void()> OnClick)
{
	using namespace LangUI;
	const FLinearColor Fill = bPrimary ? Green : Tab;
	const FLinearColor TextColor = bPrimary ? GreenInk : Ink;

	// Label on the left, the key that does the same thing on the right.
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(MakeText(WidgetTree, Label, 18, bPrimary ? EWeight::Black : EWeight::ExtraBold, TextColor)))
	{
		LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}
	if (!KeyHint.IsEmpty())
	{
		if (UHorizontalBoxSlot* KeySlot = Row->AddChildToHorizontalBox(MakeText(WidgetTree, KeyHint, 14, EWeight::ExtraBold, bPrimary ? GreenInk : InkSoft)))
		{
			KeySlot->SetVerticalAlignment(VAlign_Center);
		}
	}

	ULangTextButton* MenuButton = WidgetTree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
	MenuButton->SetupWithContent(Row, FString());
	MenuButton->SetStyle(LangUI::Button(Fill, Radius(18.f), FMargin(18.f, 13.f)));
	MenuButton->OnTapped = [OnClick](ULangTextButton*) { OnClick(); };
	if (UVerticalBoxSlot* ButtonSlot = Column->AddChildToVerticalBox(MenuButton))
	{
		ButtonSlot->SetPadding(FMargin(0.f, 6.f));
		ButtonSlot->SetHorizontalAlignment(HAlign_Fill);
	}
	return MenuButton;
}

void UGameMenuWidget::HandleReset()
{
	// Destructive and can't be undone, so the first click only changes the label to ask for confirmation.
	if (!bResetArmed)
	{
		bResetArmed = true;
		if (ResetButton)
		{
			ResetButton->GetLabel()->SetText(FText::FromString(TEXT("Click again to erase ALL progress")));
		}
		return;
	}
	if (OnResetProgress)
	{
		OnResetProgress();
	}
}
