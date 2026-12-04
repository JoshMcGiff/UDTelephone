#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HUDOverlayWidget.generated.h"

class UTextBlock;
class UBorder;
class UVerticalBox;

/**
 * The always-on overlay while exploring (replaces the text ALangGameHUD used to draw onto the canvas):
 *
 *   ( Gaeilge | 120 points | 34 words | 15 coins )               ( CURRENT QUEST                    )
 *                                                                ( [Talk to] Teighnuh for a quest   )
 *                     ( +15 points )   pop-up when points        (   then [Ask] Jeremy about <topic>, )
 *                                      or words go up            (   then [Report] to Teighnuh        )
 *
 *                     ( [E] Talk to Jeremy Beremy )   when an NPC is in range
 *                                                               [J] Journal  [M] Menu
 *
 * Builds its own layout in C++. Doesn't take input (hit-test invisible). The HUD shows it while exploring
 * and collapses it while a menu screen or the dialogue panel is open.
 * Values are re-read a few times a second; the quest card is only rebuilt when the quests change.
 */
UCLASS()
class LANGGAME_API UHUDOverlayWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Re-reads points, quests and the interact target now (otherwise done on a short timer). */
	void Refresh();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildLayout();
	void RefreshQuestCard();
	void ShowToast(const FString& Text);

	UPROPERTY() TObjectPtr<UTextBlock> LanguageText;
	UPROPERTY() TObjectPtr<UTextBlock> PointsText;
	UPROPERTY() TObjectPtr<UTextBlock> WordsText;
	UPROPERTY() TObjectPtr<UTextBlock> CoinsText;
	UPROPERTY() TObjectPtr<UBorder> QuestCard;
	UPROPERTY() TObjectPtr<UVerticalBox> QuestBody;
	UPROPERTY() TObjectPtr<UBorder> Toast;
	UPROPERTY() TObjectPtr<UTextBlock> ToastText;
	UPROPERTY() TObjectPtr<UBorder> InteractPrompt;
	UPROPERTY() TObjectPtr<UTextBlock> InteractText;

	float RefreshTimer = 0.f;
	float ToastTimeLeft = 0.f;
	/** -1 until the first refresh, so loading a save doesn't pop up "+120 points". */
	int32 LastPoints = -1;
	int32 LastWords = -1;
	/** Quests shown on the card, as text; the card is rebuilt when this changes. */
	FString QuestSignature;
};
