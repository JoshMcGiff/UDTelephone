#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "QuestCompassComponent.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class ACharacter_NPC;

/**
 * A 3D arrow floating in front of the player that points (flat, like a compass needle) at the NPC the current quest
 * needs next:
 *   quest not handed over yet        -> the giver
 *   handed over, answer not heard    -> the target (the NPC to ask)        gold
 *   answer heard                     -> back to the giver to report        green
 * Hidden when there is no quest or when the player is already next to that NPC.
 *
 * Built from the engine's basic shapes (cylinder shaft + cone head), so it needs no assets. Attach it to the player's
 * root; its relative location sets where it floats (in front of the player, a little above the ground).
 */
UCLASS(ClassGroup = (Quest), meta = (BlueprintSpawnableComponent))
class LANGGAME_API UQuestCompassComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UQuestCompassComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Hide the arrow when the NPC is closer than this (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Compass")
	float HideWithin = 350.f;

	/** Overall size of the arrow (1 = about 75 cm long). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Compass")
	float ArrowScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Compass")
	FLinearColor AskColour = FLinearColor(1.f, 0.72f, 0.1f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Compass")
	FLinearColor ReportColour = FLinearColor(0.2f, 0.85f, 0.35f);

private:
	ACharacter_NPC* FindNextNPC(bool& bReporting);
	ACharacter_NPC* FindNPC(ACharacter_NPC* Cached, const FString& Id);
	void SetShown(bool bShow);

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Shaft;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Head;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Material;

	TWeakObjectPtr<ACharacter_NPC> LastFound;
	FString LastFoundId;

	float Age = 0.f;
	float CurrentYaw = 0.f;
	bool bHasYaw = false;
};
