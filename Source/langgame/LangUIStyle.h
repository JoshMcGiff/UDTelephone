#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"

class UWidgetTree;
class UWidget;
class UTextBlock;
class UBorder;
class ULangTextButton;

/**
 * The game's shared UI look: cream rounded panels, coloured pills, the Nunito font.
 * Every C++-built screen (dialogue panel, HUD overlay, journal, word library, menu, language picker) uses
 * these, so a colour or font change here restyles the whole game.
 *
 * Colours are written as the sRGB hex values seen on screen (FColor), converted to linear by FLinearColor.
 *
 * Font: Nunito (SIL Open Font License), static weights in Content/UI/Fonts/ loaded straight from the .ttf files,
 * so no font asset is needed. If the files are missing, the engine's default font is used instead.
 * Packaged builds get the files through RuntimeDependencies in langgame.Build.cs.
 */
namespace LangUI
{
	// Panels
	inline const FLinearColor Cream      = FLinearColor(FColor(0xFF, 0xFB, 0xF0));
	inline const FLinearColor CreamEdge  = FLinearColor(FColor(0xEC, 0xDD, 0xBF));
	inline const FLinearColor Tab        = FLinearColor(FColor(0xFA, 0xF1, 0xD7));
	inline const FLinearColor Card       = FLinearColor(FColor(0xFF, 0xF7, 0xD7));
	/** Full-screen dimming behind the journal, library and menu. */
	inline const FLinearColor Backdrop   = FLinearColor(FColor(0x6E, 0x8F, 0x86, 0xE0));

	// Text
	inline const FLinearColor Ink        = FLinearColor(FColor(0x4A, 0x38, 0x26));
	inline const FLinearColor InkSoft    = FLinearColor(FColor(0x7A, 0x66, 0x50));
	/** Small upper-case section labels. */
	inline const FLinearColor InkLabel   = FLinearColor(FColor(0x8A, 0x6A, 0x44));
	inline const FLinearColor Link       = FLinearColor(FColor(0x2E, 0x6F, 0xA8));

	// Accents
	inline const FLinearColor NameTag    = FLinearColor(FColor(0x89, 0xC8, 0xEF));
	inline const FLinearColor NameTagInk = FLinearColor(FColor(0x1D, 0x3D, 0x57));
	inline const FLinearColor Gold       = FLinearColor(FColor(0xFD, 0xE7, 0x9B));
	inline const FLinearColor GoldEdge   = FLinearColor(FColor(0xE5, 0xC7, 0x66));
	inline const FLinearColor Green      = FLinearColor(FColor(0xA2, 0xDD, 0xAD));
	inline const FLinearColor GreenInk   = FLinearColor(FColor(0x1E, 0x4A, 0x28));
	inline const FLinearColor Danger     = FLinearColor(FColor(0x9A, 0x3A, 0x2E));
	inline const FLinearColor DangerEdge = FLinearColor(FColor(0xE7, 0xA5, 0x9D));
	inline const FLinearColor PlayerBubble = FLinearColor(FColor(0xDC, 0xEF, 0xFB));
	/** Translucent dark pill behind key hints ("J  Journal"). */
	inline const FLinearColor Badge      = FLinearColor(FColor(0x28, 0x1C, 0x10, 0x8C));

	// Names the dialogue panel used before the style was shared.
	inline const FLinearColor PointsTab  = Gold;
	inline const FLinearColor TabActive  = Gold;
	inline const FLinearColor Send       = Green;

	/** Colour band for a part of speech (keys are the API's "pos" names). Unknown -> CreamEdge. */
	FLinearColor PartOfSpeechBand(const FString& Pos);

	enum class EWeight : uint8 { SemiBold, Bold, ExtraBold, Black };

	/** Nunito at this size and weight (the engine default font if the .ttf files are missing). */
	FSlateFontInfo Font(int32 Size, EWeight Weight = EWeight::Bold);
	void SetFont(UTextBlock* Text, int32 Size, EWeight Weight);
	/** bHeavy: Black (titles, names); otherwise Bold (body text). */
	void SetFont(UTextBlock* Text, int32 Size, bool bHeavy = false);

	/** Same radius on every corner. Corner order elsewhere: top-left, top-right, bottom-right, bottom-left. */
	inline FVector4 Radius(float R) { return FVector4(R, R, R, R); }

	FSlateBrush Rounded(const FLinearColor& Fill, const FVector4& Radii, const FLinearColor& Edge = FLinearColor::Transparent, float EdgeWidth = 0.f);
	/** Rounded button: lighter on hover, darker when pressed, faded when disabled. */
	FButtonStyle Button(const FLinearColor& Fill, const FVector4& Radii, const FMargin& Padding = FMargin(16.f, 6.f));

	// ── Widget helpers (all built with the given widget tree) ─────────────────────────────

	UTextBlock* MakeText(UWidgetTree* Tree, const FString& Text, int32 Size, EWeight Weight = EWeight::Bold, const FLinearColor& Color = Ink);

	/** A rounded box. Put content in with SetContent. */
	UBorder* MakeBox(UWidgetTree* Tree, const FLinearColor& Fill, float CornerRadius, const FMargin& Padding,
		const FLinearColor& Edge = FLinearColor::Transparent, float EdgeWidth = 0.f);

	/** A fully rounded pill with a text label. */
	UBorder* MakePill(UWidgetTree* Tree, const FString& Label, const FLinearColor& Fill, const FLinearColor& TextColor = Ink,
		int32 Size = 14, EWeight Weight = EWeight::Black);

	/**
	 * The paper credit: its title (UGameMenuWidget::PaperTitle, from DefaultGame.ini) over the authors, centred and wrapped
	 * to MaxWidth. Shown at the bottom of the menu and of the language / character pickers.
	 */
	UWidget* MakeCredits(UWidgetTree* Tree, const FLinearColor& Color = InkSoft, float MaxWidth = 640.f);

	/** Key hint, e.g. [J] Journal: a cream key square and a label on a translucent dark pill. */
	UWidget* MakeKeyBadge(UWidgetTree* Tree, const FString& Key, const FString& Label);

	/** A styled text button. Its click goes to OnTapped as usual. */
	ULangTextButton* MakeButton(UWidgetTree* Tree, const FString& Label, const FLinearColor& Fill, const FLinearColor& TextColor = Ink,
		int32 Size = 16, float CornerRadius = 999.f, const FMargin& Padding = FMargin(18.f, 9.f));

	/** Restyles an existing button's colours (e.g. a filter tab becoming active). */
	void StyleButton(ULangTextButton* Button, const FLinearColor& Fill, const FLinearColor& TextColor,
		float CornerRadius = 999.f, const FMargin& Padding = FMargin(18.f, 9.f));
}
