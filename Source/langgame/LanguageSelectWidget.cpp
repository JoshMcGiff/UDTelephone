#include "LanguageSelectWidget.h"
#include "GameSoundSubsystem.h"
#include "LangTextButton.h"
#include "LangUIStyle.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "LearnerSubsystem.h"
#include "Engine/GameInstance.h"

/*
 * Unreal calls RebuildWidget when the widget is first shown, to create its on-screen (Slate) version.
 * A widget made from a Widget Blueprint already has its layout in WidgetTree; this native class doesn't,
 * so we fill WidgetTree here, just before the parent turns it into Slate. The RootWidget check stops the
 * layout being built twice if Unreal rebuilds the widget.
 */
TSharedRef<SWidget> ULanguageSelectWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	return Super::RebuildWidget();
}

namespace
{
	// The languages the game ships with. Others need a language pack (translation adapters, a rule bank, a word list).
	TArray<ELearningLanguage> OfferedLanguages()
	{
		TArray<ELearningLanguage> Out;
		for (ELearningLanguage Language : ULanguageLibrary::GetAllLanguages())
		{
			const FString Code = ULanguageLibrary::GetLanguageCode(Language);
			if (Code == TEXT("en") || Code == TEXT("ga"))
			{
				Out.Add(Language);
			}
		}
		return Out;
	}

	/** A box with a dashed outline around Content (Slate has no dashed brush, so the edges are rows of short bars). */
	UWidget* MakeDashedFrame(UWidgetTree* Tree, UWidget* Content, const FLinearColor& Colour)
	{
		UOverlay* Frame = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		if (UOverlaySlot* ContentSlot = Frame->AddChildToOverlay(Content))
		{
			ContentSlot->SetHorizontalAlignment(HAlign_Center);
			ContentSlot->SetVerticalAlignment(VAlign_Center);
			ContentSlot->SetPadding(FMargin(14.f, 18.f));
		}
		const float Thick = 3.f;
		auto Edge = [Tree, Frame, Colour, Thick](bool bHorizontal, EHorizontalAlignment H, EVerticalAlignment V)
		{
			UPanelWidget* Row = bHorizontal ? static_cast<UPanelWidget*>(Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass()))
			                                : static_cast<UPanelWidget*>(Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass()));
			const int32 Dashes = bHorizontal ? 9 : 12;
			for (int32 i = 0; i < Dashes * 2 - 1; ++i)
			{
				const bool bDash = i % 2 == 0;
				USizeBox* Piece = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
				if (bHorizontal) Piece->SetHeightOverride(Thick); else Piece->SetWidthOverride(Thick);
				if (bDash)
				{
					UBorder* Bar = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
					Bar->SetBrushColor(Colour);
					Piece->SetContent(Bar);
				}
				FSlateChildSize Size(ESlateSizeRule::Fill);
				Size.Value = bDash ? 1.f : 0.7f; // dash a little longer than the gap
				if (bHorizontal)
				{
					UHorizontalBoxSlot* S = Cast<UHorizontalBox>(Row)->AddChildToHorizontalBox(Piece);
					S->SetSize(Size);
				}
				else
				{
					UVerticalBoxSlot* S = Cast<UVerticalBox>(Row)->AddChildToVerticalBox(Piece);
					S->SetSize(Size);
				}
			}
			if (UOverlaySlot* EdgeSlot = Frame->AddChildToOverlay(Row))
			{
				EdgeSlot->SetHorizontalAlignment(H);
				EdgeSlot->SetVerticalAlignment(V);
			}
		};
		Edge(true, HAlign_Fill, VAlign_Top);
		Edge(true, HAlign_Fill, VAlign_Bottom);
		Edge(false, HAlign_Left, VAlign_Fill);
		Edge(false, HAlign_Right, VAlign_Fill);
		return Frame;
	}
}

// Layout: full-screen sky-coloured Border (centres its content) -> VerticalBox -> title, a row of language cards,
// Cancel. Each card is a button whose Payload is the language code ("ga"), which HandleButton maps back to the enum.
void ULanguageSelectWidget::BuildLayout()
{
	using namespace LangUI;

	// On first start nothing is behind the picker yet worth seeing, so it's opaque; from the menu it dims the game.
	UBorder* Background = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Background->SetBrushColor(bAllowCancel ? Backdrop : FLinearColor(FColor(0xBF, 0xE3, 0xF0)));
	Background->SetHorizontalAlignment(HAlign_Center);
	Background->SetVerticalAlignment(VAlign_Center);
	WidgetTree->RootWidget = Background;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Background->SetContent(Column);

	// Saved progress per language, so the player can see what they'd be switching to/from.
	const UGameInstance* GI = GetGameInstance();
	const ULearnerSubsystem* Learner = GI ? GI->GetSubsystem<ULearnerSubsystem>() : nullptr;
	const bool bHasCurrent = Learner && Learner->HasChosenLanguage();

	UTextBlock* Title = MakeText(WidgetTree, bAllowCancel ? TEXT("Switch to which language?") : TEXT("Which language do you want to learn?"), 40, EWeight::Black,
		bAllowCancel ? Cream : Ink);
	Title->SetJustification(ETextJustify::Center);
	if (UVerticalBoxSlot* TitleSlot = Column->AddChildToVerticalBox(Title))
	{
		TitleSlot->SetHorizontalAlignment(HAlign_Center);
	}
	UTextBlock* Subtitle = MakeText(WidgetTree, TEXT("You can change it later from the menu. Progress is kept for each language."), 18, EWeight::Bold,
		bAllowCancel ? Cream : InkSoft);
	if (UVerticalBoxSlot* SubtitleSlot = Column->AddChildToVerticalBox(Subtitle))
	{
		SubtitleSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 30.f));
		SubtitleSlot->SetHorizontalAlignment(HAlign_Center);
	}

	UHorizontalBox* Cards = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* CardsSlot = Column->AddChildToVerticalBox(Cards))
	{
		CardsSlot->SetHorizontalAlignment(HAlign_Center);
	}

	for (ELearningLanguage Language : OfferedLanguages())
	{
		const FString Code = ULanguageLibrary::GetLanguageCode(Language);
		const FString Native = ULanguageLibrary::GetLanguageNativeName(Language);
		const FString English = ULanguageLibrary::GetLanguageName(Language);
		const bool bIrish = Code == TEXT("ga");
		const bool bCurrent = bHasCurrent && Learner->GetLearningLanguage() == Language;
		// The highlighted card: the current language (none on first start).
		const bool bHighlight = bCurrent;

		UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		auto AddLine = [Content](UWidget* Line, float TopGap)
		{
			if (UVerticalBoxSlot* LineSlot = Content->AddChildToVerticalBox(Line))
			{
				LineSlot->SetPadding(FMargin(0.f, TopGap, 0.f, 0.f));
				LineSlot->SetHorizontalAlignment(HAlign_Center);
			}
		};

		// Top badge (Current), or an empty line of the same height so the cards line up.
		const FString BadgeText = bCurrent ? TEXT("Current") : FString();
		if (BadgeText.IsEmpty())
		{
			USizeBox* Gap = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			Gap->SetHeightOverride(22.f);
			AddLine(Gap, 0.f);
		}
		else
		{
			AddLine(MakePill(WidgetTree, BadgeText, Gold, Ink, 12, EWeight::Black), 0.f);
		}
		AddLine(MakeText(WidgetTree, Native, 26, EWeight::Black), 8.f);
		AddLine(MakeText(WidgetTree, English, 15, EWeight::Bold, InkSoft), 0.f);

		static const TMap<FString, FString> Greetings = {
			{ TEXT("ga"), TEXT("Dia duit!") }, { TEXT("fr"), TEXT("Bonjour !") }, { TEXT("de"), TEXT("Hallo!") },
			{ TEXT("es"), TEXT("¡Hola!") }, { TEXT("en"), TEXT("Hello!") },
		};
		if (const FString* Greeting = Greetings.Find(Code))
		{
			AddLine(MakePill(WidgetTree, *Greeting, bHighlight ? NameTag : Tab, bHighlight ? NameTagInk : Ink, 16), 12.f);
		}

		FString Progress = TEXT("New");
		if (Learner)
		{
			const int32 Points = Learner->GetPointsFor(Language);
			const int32 Words = Learner->GetWordCountFor(Language);
			if (Points > 0 || Words > 0)
			{
				Progress = FString::Printf(TEXT("%d points, %d words"), Points, Words);
			}
		}
		AddLine(MakeText(WidgetTree, Progress, 13, EWeight::Bold, InkSoft), 8.f);
		if (bIrish)
		{
			// Irish runs through English: the model writes English and a translation adapter turns it into Irish (and back).
			UTextBlock* Needs = MakeText(WidgetTree, TEXT("Requires an Irish translation adapter / model"), 12, EWeight::Bold, InkSoft);
			Needs->SetJustification(ETextJustify::Center);
			Needs->SetAutoWrapText(true);
			AddLine(Needs, 6.f);
		}

		ULangTextButton* CardButton = WidgetTree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
		CardButton->SetupWithContent(Content, Code);
		{
			const FLinearColor Fill = bHighlight ? LangUI::Card : Cream;
			const FLinearColor Edge = bHighlight ? GoldEdge : CreamEdge;
			FButtonStyle Style = LangUI::Button(Fill, Radius(24.f), FMargin(14.f, 18.f));
			Style.SetNormal(Rounded(Fill, Radius(24.f), Edge, 4.f));
			Style.SetHovered(Rounded(FMath::Lerp(Fill, FLinearColor::White, 0.4f), Radius(24.f), GoldEdge, 4.f));
			Style.SetPressed(Rounded(FMath::Lerp(Fill, Gold, 0.4f), Radius(24.f), GoldEdge, 4.f));
			CardButton->SetStyle(Style);
		}
		TWeakObjectPtr<ULanguageSelectWidget> WeakThis(this);
		CardButton->OnTapped = [WeakThis](ULangTextButton* Clicked)
		{
			if (ULanguageSelectWidget* Self = WeakThis.Get())
			{
				Self->HandleButton(Clicked);
			}
		};

		USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		CardSize->SetWidthOverride(200.f);
		CardSize->SetContent(CardButton);
		if (UHorizontalBoxSlot* CardSlot = Cards->AddChildToHorizontalBox(CardSize))
		{
			CardSlot->SetPadding(FMargin(8.f, 0.f));
		}
	}

	// An empty, dashed slot: more languages come from language packs, not from code.
	{
		const FLinearColor Faint = bAllowCancel ? Cream : InkSoft;
		UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		auto AddLine = [Content](UWidget* Line, float TopGap)
		{
			if (UVerticalBoxSlot* LineSlot = Content->AddChildToVerticalBox(Line))
			{
				LineSlot->SetPadding(FMargin(0.f, TopGap, 0.f, 0.f));
				LineSlot->SetHorizontalAlignment(HAlign_Center);
			}
		};
		AddLine(MakeText(WidgetTree, TEXT("+"), 40, EWeight::Black, Faint), 0.f);
		AddLine(MakeText(WidgetTree, TEXT("Add a language"), 18, EWeight::Black, Faint), 2.f);
		UTextBlock* How = MakeText(WidgetTree, TEXT("Add a new language by making a language pack"), 13, EWeight::Bold, Faint);
		How->SetJustification(ETextJustify::Center);
		How->SetAutoWrapText(true);
		AddLine(How, 8.f);

		USizeBox* CardSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		CardSize->SetWidthOverride(200.f);
		CardSize->SetContent(MakeDashedFrame(WidgetTree, Content, Faint));
		if (UHorizontalBoxSlot* CardSlot = Cards->AddChildToHorizontalBox(CardSize))
		{
			CardSlot->SetPadding(FMargin(8.f, 0.f));
		}
	}

	if (bAllowCancel)
	{
		ULangTextButton* Cancel = MakeButton(WidgetTree, TEXT("Cancel"), Cream, Ink, 16, 999.f, FMargin(26.f, 10.f));
		TWeakObjectPtr<ULanguageSelectWidget> WeakThis(this);
		Cancel->OnTapped = [WeakThis](ULangTextButton*)
		{
			ULanguageSelectWidget* Self = WeakThis.Get();
			if (Self && Self->OnCancelled)
			{
				UGameSoundSubsystem::Play(Self, ELangSound::MenuBack);
				Self->OnCancelled();
			}
		};
		if (UVerticalBoxSlot* CancelSlot = Column->AddChildToVerticalBox(Cancel))
		{
			CancelSlot->SetPadding(FMargin(0.f, 28.f, 0.f, 0.f));
			CancelSlot->SetHorizontalAlignment(HAlign_Center);
		}
	}

	if (UVerticalBoxSlot* CreditSlot = Column->AddChildToVerticalBox(MakeCredits(WidgetTree, bAllowCancel ? Cream : InkSoft)))
	{
		CreditSlot->SetPadding(FMargin(0.f, 36.f, 0.f, 0.f));
		CreditSlot->SetHorizontalAlignment(HAlign_Center);
	}
}

void ULanguageSelectWidget::HandleButton(ULangTextButton* Button)
{
	for (ELearningLanguage Language : OfferedLanguages())
	{
		if (ULanguageLibrary::GetLanguageCode(Language) == Button->Payload)
		{
			if (OnLanguagePicked)
			{
				UGameSoundSubsystem::Play(this, ELangSound::MenuOpen);
				OnLanguagePicked(Language);
			}
			return;
		}
	}
}
