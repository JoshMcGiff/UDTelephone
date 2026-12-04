#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "LanguageTypes.h"
#include "LanguageSelectWidget.generated.h"

class ULangTextButton;

/**
 * Full-screen "which language do you want to learn?" picker shown on game start.
 * Builds its own layout in C++, so no Widget Blueprint is needed.
 */
UCLASS()
class LANGGAME_API ULanguageSelectWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	TFunction<void(ELearningLanguage Language)> OnLanguagePicked;

	/** Called if the player presses Cancel (only shown when bAllowCancel is set). */
	TFunction<void()> OnCancelled;

	/**
	 * Set before adding to the viewport. False on first start (a language must be chosen);
	 * true when opened from the menu to switch language, which adds a Cancel button.
	 */
	bool bAllowCancel = false;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildLayout();
	void HandleButton(ULangTextButton* Button);
};
