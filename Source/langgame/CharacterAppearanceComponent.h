/*
 * CharacterAppearanceComponent
 *
 * Builds a character from the modular parts made by models/modular (see models/CHARACTER_PIPELINE.md) and brings the
 * face to life:
 *   - Body (man / woman) on the owner's Mesh, plus Outfit (top or dress), Pants (man only), Face and Hair as extra
 *     skeletal mesh components that follow the body (Leader Pose). One skeleton, so any hair fits any body.
 *   - Skin tone, outfit / pants / hair design and the face's eyes, resting mouth and brows. 0 = random: picked from a
 *     seed (the NPC's BaseName), so an NPC looks the same every session. Set a number to choose it by hand.
 *   - Blinks every few seconds, moves the mouth while a line is being said (TalkForText), and pulls a face to match
 *     the current emote (laugh, shocked, sad, ...).
 *
 * Assets live under ContentRoot, imported by models/modular/ue_import.py:
 *   Meshes/SK_<Part>, Textures/<Texture>, Materials/M_CharSkin | M_CharPart | M_CharPartMasked | M_CharFace,
 *   Anims/A_Char_<Action>.
 */
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CharacterAnimComponent.h"
#include "CharacterAppearanceComponent.generated.h"

class USkeletalMesh;
class USkeletalMeshComponent;
class UMaterialInstanceDynamic;

UENUM(BlueprintType)
enum class ECharacterBodyType : uint8
{
	/** Man or woman to match the NPC's Gender (the player: woman unless set). */
	FromGender,
	Man,
	Woman,
};

/** The player's gender, chosen on the character picker. Separate from the body: a non-binary player picks either body. */
UENUM(BlueprintType)
enum class ECharacterGender : uint8
{
	Woman,
	Man,
	NonBinary,
};

/** Which variant of each part to use. 0 = random (stable per seed). The numbers match the PSD layers. */
USTRUCT(BlueprintType)
struct FCharacterAppearance
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance")
	ECharacterBodyType Body = ECharacterBodyType::FromGender;

	/** 1 lightest .. 4 darkest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance", meta = (ClampMin = "0", ClampMax = "4"))
	int32 SkinTone = 0;

	/** Top (man) or dress (woman), 1-4. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance", meta = (ClampMin = "0", ClampMax = "4"))
	int32 Outfit = 0;

	/** Man only, 1-4. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance", meta = (ClampMin = "0", ClampMax = "4"))
	int32 Pants = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance", meta = (ClampMin = "0", ClampMax = "8"))
	int32 Hair = 0;

	/** 1-8 (8 = drawn closed eyes; random picks only 1-7). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance", meta = (ClampMin = "0", ClampMax = "8"))
	int32 Eyes = 0;

	/** Resting mouth, 1-6 (3 and 4 are open; random picks 1, 2 or 6). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance", meta = (ClampMin = "0", ClampMax = "6"))
	int32 Mouth = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance", meta = (ClampMin = "0", ClampMax = "5"))
	int32 Brows = 0;
};

UCLASS(ClassGroup = (Animation), meta = (BlueprintSpawnableComponent))
class LANGGAME_API UCharacterAppearanceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCharacterAppearanceComponent();

	/** If false, the owner keeps the mesh set in its Blueprint and nothing here runs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance")
	bool bUseModularCharacter = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance")
	FCharacterAppearance Appearance;

	/**
	 * Scale the body so it is this tall (cm), feet on the bottom of the capsule. 0 = as tall as the capsule.
	 * The models are ~382 cm as imported. Negative = leave the Blueprint's mesh transform alone.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance")
	float TargetHeight = 0.f;

	/** Where ue_import.py put the assets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance|Assets")
	FString ContentRoot = TEXT("/Game/Characters/Modular");

	/** Seconds between blinks: random in [min, max]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance|Face", meta = (ClampMin = "0.5"))
	float BlinkIntervalMin = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance|Face", meta = (ClampMin = "0.5"))
	float BlinkIntervalMax = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance|Face", meta = (ClampMin = "0.05"))
	float BlinkDuration = 0.18f;

	/** TalkForText talks for this long per word (clamped to TalkMinSeconds..TalkMaxSeconds). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance|Face", meta = (ClampMin = "0"))
	float TalkSecondsPerWord = 0.22f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance|Face", meta = (ClampMin = "0"))
	float TalkMinSeconds = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance|Face", meta = (ClampMin = "0"))
	float TalkMaxSeconds = 8.f;
	/** Seconds between new mouth shapes while talking. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance|Face", meta = (ClampMin = "0.03"))
	float TalkMouthInterval = 0.09f;

	/**
	 * Builds the character. Random parts (0s in Appearance) come from SeedKey, so the same key gives the same look.
	 * bMaleIfFromGender picks the body when Appearance.Body is FromGender. Safe to call again (e.g. after a change).
	 * False if the modular character is off or not imported (the owner keeps its mesh).
	 */
	UFUNCTION(BlueprintCallable, Category = "Appearance")
	bool ApplyAppearance(const FString& SeedKey, bool bMaleIfFromGender);

	/** The look actually in use (randoms filled in). */
	UFUNCTION(BlueprintPure, Category = "Appearance")
	FCharacterAppearance GetResolvedAppearance() const { return Resolved; }

	/** Moves the mouth for a time that fits the line's length. */
	UFUNCTION(BlueprintCallable, Category = "Appearance|Face")
	void TalkForText(const FString& Text);

	UFUNCTION(BlueprintCallable, Category = "Appearance|Face")
	void TalkFor(float Seconds);

	UFUNCTION(BlueprintCallable, Category = "Appearance|Face")
	void StopTalking();

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	USkeletalMeshComponent* GetBody() const;
	void FitToCapsule(USkeletalMeshComponent* Body, USkeletalMesh* Mesh);
	USkeletalMeshComponent* MakePart(FName Name);
	void SetPart(USkeletalMeshComponent* Comp, const FString& MeshName, const FString& TextureName);
	void SetupFace();
	void SetMorph(FName Morph, float Value);
	void SetFaceIndex(UMaterialInstanceDynamic* Mid, int32 Variant);

	template <typename T>
	T* LoadAsset(const FString& SubFolder, const FString& Name) const;

	FCharacterAppearance Resolved;
	bool bMan = false;
	bool bApplied = false;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> OutfitComp;
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> PantsComp;
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> FaceComp;
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> HairComp;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> EyesMid;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MouthMid;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BrowsMid;

	// Face state
	float NextBlinkIn = 3.f;
	float BlinkT = -1.f;          // < 0: not blinking, else seconds into the blink
	float TalkLeft = 0.f;
	float MouthTimer = 0.f;
	float MouthCloseTarget = 0.f;
	float MouthClose = 0.f;
	int32 ShownEyes = -1, ShownMouth = -1;
	float ShownBrowsUp = 0.f;
};
