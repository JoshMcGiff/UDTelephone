#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameFramework/Actor.h"
#include "CharacterAnimComponent.h"
#include "CharacterAppearanceComponent.h"
#include "CharacterSelectWidget.generated.h"

class UCharacterAppearanceComponent;
class UTextBlock;
class UWidget;
class USceneCaptureComponent2D;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UTextureRenderTarget2D;

/**
 * One character model, idling in front of its own camera, for the live portraits on the character picker.
 * Spawned far above the level and only while the picker is open. The camera draws this actor and nothing else.
 */
UCLASS(NotPlaceable, Transient)
class LANGGAME_API ACharacterPreview : public AActor
{
	GENERATED_BODY()

public:
	ACharacterPreview();

	/** Sets the model and starts its idle. Returns the texture the camera draws into. */
	UTextureRenderTarget2D* Show(ECharacterBody Body);
	/** Dresses the model in this look (Body Man or Woman); call again to change it. Returns the same texture each time. */
	UTextureRenderTarget2D* ShowLook(const FCharacterAppearance& Look);

private:
	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Model;
	/** Dresses the model: clothes, face and hair. */
	UPROPERTY()
	TObjectPtr<UCharacterAppearanceComponent> Appearance;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Backdrop;
	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> Capture;
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> Target;
};

/**
 * Full-screen character customiser, shown after the language picker when no character is saved: gender (woman, man,
 * non-binary), and for non-binary the body style, then skin, hair, eyes, brows, mouth, top / dress and trousers, each
 * stepped with < >, a Randomise button and a live preview. Builds its own layout in C++, so no Widget Blueprint is needed.
 */
UCLASS()
class LANGGAME_API UCharacterSelectWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Look.Body is Man or Woman (never FromGender); every part is set (no 0s). */
	TFunction<void(ECharacterGender Gender, const FCharacterAppearance& Look)> OnCharacterPicked;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeDestruct() override;

private:
	/** One row per choice; Values[Row] is the 0-based option. */
	enum ERow : int32 { RowGender, RowStyle, RowSkin, RowHair, RowEyes, RowBrows, RowMouth, RowOutfit, RowPants, RowCount };

	void BuildLayout();
	UWidget* MakeRow(ERow Row, const FString& Label);
	void Step(ERow Row, int32 Delta);
	void Randomise();
	/** Updates the value labels, hides rows that don't apply, and re-dresses the preview. */
	void Refresh();
	bool IsManBody() const;
	FCharacterAppearance MakeLook() const;
	static int32 OptionCount(ERow Row);

	int32 Values[RowCount] = {};

	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> ValueTexts;
	UPROPERTY()
	TArray<TObjectPtr<UWidget>> Rows;
	UPROPERTY()
	TObjectPtr<UTextBlock> OutfitLabel;

	UPROPERTY()
	TArray<TObjectPtr<ACharacterPreview>> Previews;
};
