#include "LangTextButton.h"
#include "LangUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Components/ButtonSlot.h"

void ULangTextButton::Setup(UWidgetTree* Tree, const FString& LabelText, const FString& InPayload, int32 FontSize)
{
	Payload = InPayload;

	Label = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Label->SetText(FText::FromString(LabelText));
	Label->SetFont(LangUI::Font(FontSize, LangUI::EWeight::Bold));
	SetContent(Label);

	OnClicked.AddUniqueDynamic(this, &ULangTextButton::HandleClicked);
}

void ULangTextButton::SetupWithContent(UWidget* Content, const FString& InPayload)
{
	Payload = InPayload;

	// Buttons centre their content by default, which made multi-line entries of different widths look
	// misaligned. Fill instead, so the content starts at the left edge like normal text.
	if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(SetContent(Content)))
	{
		ContentSlot->SetHorizontalAlignment(HAlign_Fill);
		ContentSlot->SetVerticalAlignment(VAlign_Fill);
	}
	OnClicked.AddUniqueDynamic(this, &ULangTextButton::HandleClicked);
}

void ULangTextButton::MakeFlat()
{
	FButtonStyle Style = GetStyle();
	Style.Normal.TintColor = FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.f));
	Style.Hovered.TintColor = FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.15f));
	Style.Pressed.TintColor = FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.3f));
	Style.NormalPadding = FMargin(2.f, 1.f);
	Style.PressedPadding = FMargin(2.f, 1.f);
	SetStyle(Style);
}

void ULangTextButton::HandleClicked()
{
	if (OnTapped)
	{
		OnTapped(this);
	}
}
