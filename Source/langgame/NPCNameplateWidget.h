#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "NPCNameplateWidget.generated.h"

class ACharacter_NPC;
class UBorder;
class UTextBlock;

/**
 * Floats over an NPC's head (shown by the NPC's Nameplate widget component, in screen space):
 *
 *        ( ! )        quest marker: "!" new quest (gold), "..." ask me (blue), "?" report back (green)
 *    Jeremy Beremy    name: large white text with a dark outline
 *
 * Hidden when the player is far away, and while a conversation or menu screen is open.
 * The marker comes from UQuestSubsystem::GetMarkerFor and is re-checked a few times a second.
 */
UCLASS()
class LANGGAME_API UNPCNameplateWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetNPC(ACharacter_NPC* InNPC);

	/** Re-checks visibility, name and marker. Called by the owning NPC on a timer: a collapsed widget doesn't tick, so it can't wake itself. */
	void Refresh();

	/** Beyond this distance from the player (cm) the nameplate hides. */
	float MaxShowDistance = 1800.f;

	/** Size of the name text, and the thickness of its dark outline (set before the widget is built). */
	int32 NameFontSize = 24;
	int32 NameOutlineSize = 3;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildLayout();

	TWeakObjectPtr<ACharacter_NPC> NPC;

	UPROPERTY() TObjectPtr<UTextBlock> NameText;
	UPROPERTY() TObjectPtr<UBorder> MarkerBubble;
	UPROPERTY() TObjectPtr<UTextBlock> MarkerText;
};
