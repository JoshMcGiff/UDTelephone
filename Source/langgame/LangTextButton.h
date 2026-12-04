#pragma once

#include "CoreMinimal.h"
#include "Components/Button.h"
#include "LangTextButton.generated.h"

class UTextBlock;
class UWidgetTree;

/**
 * A button with a text label and a string payload, built from C++.
 * Used for tappable words in NPC dialogue and for the language picker.
 *
 * Why a subclass: UButton's OnClicked event carries no parameters, so one handler can't tell which of
 * thirty word buttons was clicked. This button stores its own Payload and passes itself to OnTapped.
 *
 * Usage:
 *   ULangTextButton* B = WidgetTree->ConstructWidget<ULangTextButton>(ULangTextButton::StaticClass());
 *   B->Setup(WidgetTree, TEXT("Hola,"), TEXT("hola"));   // label shown, payload carried
 *   B->OnTapped = [](ULangTextButton* Clicked) { ... Clicked->Payload ... };
 */
UCLASS()
class LANGGAME_API ULangTextButton : public UButton
{
	GENERATED_BODY()

public:
	/** Creates the label inside the button and hooks up the click. Call once after ConstructWidget. */
	void Setup(UWidgetTree* Tree, const FString& LabelText, const FString& InPayload, int32 FontSize = 18);

	/** Like Setup, but with any widget as the button's content (e.g. several lines of text). GetLabel() is then null. */
	void SetupWithContent(UWidget* Content, const FString& InPayload);

	/** No background until hovered, so a row of words reads like normal text. */
	void MakeFlat();

	/**
	 * Whether the button can take keyboard focus (default true). Call right after ConstructWidget, before the
	 * button is shown. Unfocusable buttons leave focus where it was when clicked, so Enter/Space don't re-click them.
	 */
	void SetFocusable(bool bFocusable) { InitIsFocusable(bFocusable); }

	FString Payload;

	/** Called on click. */
	TFunction<void(ULangTextButton* Button)> OnTapped;

	UTextBlock* GetLabel() const { return Label; }

private:
	UFUNCTION()
	void HandleClicked();

	UPROPERTY()
	TObjectPtr<UTextBlock> Label;
};
