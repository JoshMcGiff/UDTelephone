#include "LangUIStyle.h"
#include "LangTextButton.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameMenuWidget.h"
#include "Fonts/CompositeFont.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"

namespace LangUI
{
	namespace
	{
		const TCHAR* WeightName(EWeight Weight)
		{
			switch (Weight)
			{
			case EWeight::SemiBold:  return TEXT("SemiBold");
			case EWeight::ExtraBold: return TEXT("ExtraBold");
			case EWeight::Black:     return TEXT("Black");
			default:                 return TEXT("Bold");
			}
		}

		/** Built once from Content/UI/Fonts/Nunito-<Weight>.ttf. Null if the files aren't there. */
		TSharedPtr<const FCompositeFont> GetNunito()
		{
			static TSharedPtr<const FCompositeFont> Cached;
			static bool bTried = false;
			if (!bTried)
			{
				bTried = true;
				const FString Dir = FPaths::ProjectContentDir() / TEXT("UI/Fonts");
				TSharedRef<FCompositeFont> Composite = MakeShared<FCompositeFont>();
				for (EWeight Weight : { EWeight::SemiBold, EWeight::Bold, EWeight::ExtraBold, EWeight::Black })
				{
					const FString File = Dir / FString::Printf(TEXT("Nunito-%s.ttf"), WeightName(Weight));
					if (!IFileManager::Get().FileExists(*File))
					{
						UE_LOG(LogTemp, Warning, TEXT("[UI] Font file missing: %s (using the default font)."), *File);
						return Cached;
					}
					Composite->DefaultTypeface.AppendFont(WeightName(Weight), File, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
				}
				Cached = Composite;
			}
			return Cached;
		}
	}

	FLinearColor PartOfSpeechBand(const FString& Pos)
	{
		static const TMap<FString, FLinearColor> Bands = {
			{ TEXT("noun"),        FLinearColor(FColor(0x59, 0xA2, 0xE5)) },
			{ TEXT("verb"),        FLinearColor(FColor(0xE7, 0x76, 0x69)) },
			{ TEXT("adjective"),   FLinearColor(FColor(0x65, 0xC4, 0x7C)) },
			{ TEXT("adverb"),      FLinearColor(FColor(0xBF, 0x86, 0xD7)) },
			{ TEXT("pronoun"),     FLinearColor(FColor(0x00, 0xBC, 0xC4)) },
			{ TEXT("preposition"), FLinearColor(FColor(0xE5, 0xB3, 0x38)) },
		};
		const FLinearColor* Found = Bands.Find(Pos.ToLower());
		return Found ? *Found : CreamEdge;
	}

	FSlateFontInfo Font(int32 Size, EWeight Weight)
	{
		if (TSharedPtr<const FCompositeFont> Nunito = GetNunito())
		{
			return FSlateFontInfo(Nunito, Size, WeightName(Weight));
		}
		return FCoreStyle::GetDefaultFontStyle(Weight == EWeight::SemiBold ? TEXT("Regular") : TEXT("Bold"), Size);
	}

	void SetFont(UTextBlock* Text, int32 Size, EWeight Weight)
	{
		if (Text)
		{
			Text->SetFont(Font(Size, Weight));
		}
	}

	void SetFont(UTextBlock* Text, int32 Size, bool bHeavy)
	{
		SetFont(Text, Size, bHeavy ? EWeight::Black : EWeight::Bold);
	}

	FSlateBrush Rounded(const FLinearColor& Fill, const FVector4& Radii, const FLinearColor& Edge, float EdgeWidth)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(Fill);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(Radii, FSlateColor(Edge), EdgeWidth);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		return Brush;
	}

	FButtonStyle Button(const FLinearColor& Fill, const FVector4& Radii, const FMargin& Padding)
	{
		// A darker outline of the fill colour, so pale buttons (cream, tan) still read as buttons on the cream panels;
		// hovering turns the outline gold. Transparent buttons get no outline.
		const bool bSolid = Fill.A > 0.5f;
		const FLinearColor Edge = bSolid ? FMath::Lerp(Fill, Ink, 0.3f) : FLinearColor::Transparent;
		const float EdgeWidth = bSolid ? 2.f : 0.f;
		FButtonStyle Style;
		Style.SetNormal(Rounded(Fill, Radii, Edge, EdgeWidth));
		Style.SetHovered(Rounded(FMath::Lerp(Fill, FLinearColor::White, 0.3f), Radii, bSolid ? GoldEdge : FLinearColor::Transparent, bSolid ? 3.f : 0.f));
		Style.SetPressed(Rounded(FMath::Lerp(Fill, FLinearColor::Black, 0.12f), Radii, Edge, EdgeWidth));
		Style.SetDisabled(Rounded(Fill.CopyWithNewOpacity(0.5f), Radii, Edge.CopyWithNewOpacity(Edge.A * 0.5f), EdgeWidth));
		Style.SetNormalPadding(Padding);
		Style.SetPressedPadding(FMargin(Padding.Left, Padding.Top + 1.f, Padding.Right, FMath::Max(0.f, Padding.Bottom - 1.f)));
		return Style;
	}

	UTextBlock* MakeText(UWidgetTree* Tree, const FString& Text, int32 Size, EWeight Weight, const FLinearColor& Color)
	{
		UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Block->SetText(FText::FromString(Text));
		Block->SetFont(Font(Size, Weight));
		Block->SetColorAndOpacity(FSlateColor(Color));
		return Block;
	}

	UBorder* MakeBox(UWidgetTree* Tree, const FLinearColor& Fill, float CornerRadius, const FMargin& Padding, const FLinearColor& Edge, float EdgeWidth)
	{
		UBorder* Box = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Box->SetBrush(Rounded(Fill, Radius(CornerRadius), Edge, EdgeWidth));
		Box->SetBrushColor(FLinearColor::White);
		Box->SetPadding(Padding);
		return Box;
	}

	UWidget* MakeCredits(UWidgetTree* Tree, const FLinearColor& Color, float MaxWidth)
	{
		UVerticalBox* Lines = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		auto Add = [Tree, Lines, &Color](const FString& Text, int32 Size, EWeight Weight, float TopGap)
		{
			UTextBlock* Line = MakeText(Tree, Text, Size, Weight, Color);
			Line->SetJustification(ETextJustify::Center);
			Line->SetAutoWrapText(true);
			if (UVerticalBoxSlot* LineSlot = Lines->AddChildToVerticalBox(Line))
			{
				LineSlot->SetPadding(FMargin(0.f, TopGap, 0.f, 0.f));
				LineSlot->SetHorizontalAlignment(HAlign_Fill);
			}
		};
		const FString& Title = GetDefault<UGameMenuWidget>()->PaperTitle;
		if (!Title.IsEmpty())
		{
			Add(Title, 13, EWeight::ExtraBold, 0.f);
		}
		Add(TEXT("Josh McGiff (TEIC, University of Limerick) and Derek Hargitt (Independent)"), 12, EWeight::Bold, Title.IsEmpty() ? 0.f : 4.f);
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetMaxDesiredWidth(MaxWidth);
		Box->SetContent(Lines);
		return Box;
	}

	UBorder* MakePill(UWidgetTree* Tree, const FString& Label, const FLinearColor& Fill, const FLinearColor& TextColor, int32 Size, EWeight Weight)
	{
		UBorder* Pill = MakeBox(Tree, Fill, 999.f, FMargin(Size * 0.85f, Size * 0.25f));
		Pill->SetContent(MakeText(Tree, Label, Size, Weight, TextColor));
		Pill->SetHorizontalAlignment(HAlign_Center);
		Pill->SetVerticalAlignment(VAlign_Center);
		return Pill;
	}

	UWidget* MakeKeyBadge(UWidgetTree* Tree, const FString& Key, const FString& Label)
	{
		UBorder* Pill = MakeBox(Tree, Badge, 999.f, FMargin(6.f, 6.f, 14.f, 6.f));
		UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		Pill->SetContent(Row);

		USizeBox* KeySize = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		KeySize->SetMinDesiredWidth(28.f);
		KeySize->SetHeightOverride(28.f);
		UBorder* KeyBox = MakeBox(Tree, Cream, 8.f, FMargin(6.f, 0.f));
		KeyBox->SetHorizontalAlignment(HAlign_Center);
		KeyBox->SetVerticalAlignment(VAlign_Center);
		KeyBox->SetContent(MakeText(Tree, Key, 15, EWeight::Black, Ink));
		KeySize->SetContent(KeyBox);
		if (UHorizontalBoxSlot* KeySlot = Row->AddChildToHorizontalBox(KeySize))
		{
			KeySlot->SetVerticalAlignment(VAlign_Center);
		}
		if (UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(MakeText(Tree, Label, 15, EWeight::ExtraBold, FLinearColor::White)))
		{
			LabelSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
			LabelSlot->SetVerticalAlignment(VAlign_Center);
		}
		return Pill;
	}

	void StyleButton(ULangTextButton* Target, const FLinearColor& Fill, const FLinearColor& TextColor, float CornerRadius, const FMargin& Padding)
	{
		if (!Target)
		{
			return;
		}
		Target->SetStyle(LangUI::Button(Fill, Radius(CornerRadius), Padding));
		Target->SetBackgroundColor(FLinearColor::White);
		if (UTextBlock* Label = Target->GetLabel())
		{
			Label->SetColorAndOpacity(FSlateColor(TextColor));
		}
	}

	ULangTextButton* MakeButton(UWidgetTree* Tree, const FString& Label, const FLinearColor& Fill, const FLinearColor& TextColor,
		int32 Size, float CornerRadius, const FMargin& Padding)
	{
		ULangTextButton* Result = Tree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
		Result->Setup(Tree, Label, FString(), Size);
		if (UTextBlock* Text = Result->GetLabel())
		{
			Text->SetFont(Font(Size, EWeight::ExtraBold));
		}
		StyleButton(Result, Fill, TextColor, CornerRadius, Padding);
		Result->SetCursor(EMouseCursor::Hand);
		return Result;
	}
}
