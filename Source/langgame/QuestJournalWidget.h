/*
 * QuestJournalWidget
 *
 * Full-screen quest journal, opened with J (or from the menu), laid out like a notebook with two panes:
 *
 *   Tabs   — In progress (current language), Completed (newest first), Paused (other languages), with counts.
 *   Middle — the active tab's quest cards. Each shows who the quest is for, the next step as a pill and the coin
 *            reward (paid, or to be paid on completion). Clicking a card selects it.
 *   Right  — the selected quest's conversation as chat bubbles, with the points earned so far.
 *
 * Builds its own layout in C++ (no Widget Blueprint needed). Call Refresh() after adding it to the
 * viewport, or whenever quests change while it's open.
 */
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "NPCQuestTypes.h"
#include "QuestJournalWidget.generated.h"

class UVerticalBox;
class UTextBlock;
class UScrollBox;
class UHorizontalBox;

UCLASS()
class LANGGAME_API UQuestJournalWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Redraws the current view (list, or the open quest's log) from the latest quest data. */
	void Refresh();

	/** Called when the player presses Close. */
	TFunction<void()> OnClose;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildLayout();
	/** Refills the quest list (left pane). */
	void ShowList();
	/** Shows one quest's conversation in the right pane and highlights its card. */
	void ShowLog(int32 QuestId);

	/** Adds one line of text. Parent defaults to the quest list. */
	UTextBlock* AddLine(const FString& Text, int32 FontSize, const FLinearColor& Color, float TopPadding = 0.f, UVerticalBox* Parent = nullptr);
	void AddSectionHeader(const FString& Text);
	/** One clickable quest card: title, who it's for, the next step (as a pill), reward. Clicking shows its log. */
	void AddQuestEntry(const FNPCQuest& Quest, const FString& StepLabel, const FString& StepText, const FLinearColor& StepColor, const FLinearColor& StepInk);

	enum class ETab : uint8 { InProgress, Completed, Paused };
	ETab ActiveTab = ETab::InProgress;
	/** Switches tab and selects that tab's first quest. */
	void SelectTab(ETab Tab);
	/** The quests listed under a tab, in display order. */
	TArray<FNPCQuest> GetTabQuests(ETab Tab) const;

	/** Tab buttons (left column), rebuilt with the list so the counts and highlight stay current. */
	UPROPERTY()
	TObjectPtr<UVerticalBox> Tabs;

	/** Quest cards (middle pane). */
	UPROPERTY()
	TObjectPtr<UVerticalBox> List;

	UPROPERTY()
	TObjectPtr<UScrollBox> Scroll;

	/** The selected quest's conversation (right pane). */
	UPROPERTY()
	TObjectPtr<UVerticalBox> LogList;

	UPROPERTY()
	TObjectPtr<UScrollBox> LogScroll;

	/** "Gaeilge - 120 points - 15 coins" line under the title. */
	UPROPERTY()
	TObjectPtr<UTextBlock> Summary;

	/** The quest whose log is shown, or INDEX_NONE for none. */
	int32 OpenQuestId = INDEX_NONE;
};
