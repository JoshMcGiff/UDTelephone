/*
 * CharacterAppearanceComponent implementation. See CharacterAppearanceComponent.h for an overview.
 */
#include "CharacterAppearanceComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	/** Skin tones sampled from the PSD bases (sRGB), see models/modular/textures/skin.json. */
	const TCHAR* SkinHex[] = { TEXT("FCF4CC"), TEXT("DCC47C"), TEXT("8C6444"), TEXT("644434") };

	/** Cells per face atlas (models/modular/textures/face.json). Nose: man skin 1-4, then woman skin 1-4. */
	constexpr int32 EyeCells = 8, MouthCells = 6, BrowCells = 5, NoseCells = 8;
	constexpr int32 ClosedEyes = 8;   // the drawn closed eyes, used mid-blink
	constexpr int32 TalkMouth = 3;    // open mouth the MouthClose morph animates while talking

	/** A face to pull during an emote. 0 = keep the character's own. */
	struct FExpression { int32 Mouth = 0; int32 Eyes = 0; float BrowsUp = 0.f; };

	FExpression ExpressionFor(ECharacterEmote Emote, bool bThinking)
	{
		if (bThinking && Emote == ECharacterEmote::None) return { 5, 0, 0.3f };
		switch (Emote)
		{
		case ECharacterEmote::Wave:      return { 1, 0, 0.3f };
		case ECharacterEmote::Overjoyed: return { 3, 0, 1.f };
		case ECharacterEmote::Laugh:     return { 3, ClosedEyes, 0.5f };
		case ECharacterEmote::Clap:      return { 4, 0, 0.4f };
		case ECharacterEmote::Loving:    return { 1, ClosedEyes, 0.3f };
		case ECharacterEmote::Angry:     return { 2, 0, 0.f };
		case ECharacterEmote::Thinking:  return { 5, 0, 0.3f };
		case ECharacterEmote::Shocked:   return { 4, 0, 1.f };
		case ECharacterEmote::Scared:    return { 2, 0, 1.f };
		case ECharacterEmote::Sad:       return { 6, 0, 0.5f };
		case ECharacterEmote::Nod:       return { 1, 0, 0.f };
		case ECharacterEmote::HeadShake: return { 2, 0, 0.f };
		case ECharacterEmote::Shrug:     return { 5, 0, 0.7f };
		default:                         return {};
		}
	}
}

UCharacterAppearanceComponent::UCharacterAppearanceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // on once ApplyAppearance has built the face
}

USkeletalMeshComponent* UCharacterAppearanceComponent::GetBody() const
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	return Character ? Character->GetMesh() : GetOwner()->FindComponentByClass<USkeletalMeshComponent>();
}

template <typename T>
T* UCharacterAppearanceComponent::LoadAsset(const FString& SubFolder, const FString& Name) const
{
	const FString Path = FString::Printf(TEXT("%s/%s/%s.%s"), *ContentRoot, *SubFolder, *Name, *Name);
	T* Asset = LoadObject<T>(nullptr, *Path);
	if (!Asset)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Appearance] %s: %s not found (run models/modular/ue_import.py in the editor)."),
			*GetNameSafe(GetOwner()), *Path);
	}
	return Asset;
}

USkeletalMeshComponent* UCharacterAppearanceComponent::MakePart(FName Name)
{
	USkeletalMeshComponent* Body = GetBody();
	USkeletalMeshComponent* Comp = NewObject<USkeletalMeshComponent>(GetOwner(), Name);
	Comp->SetupAttachment(Body);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetGenerateOverlapEvents(false);
	Comp->SetCanEverAffectNavigation(false);
	Comp->RegisterComponent();
	GetOwner()->AddInstanceComponent(Comp);
	Comp->SetLeaderPoseComponent(Body);
	return Comp;
}

void UCharacterAppearanceComponent::SetPart(USkeletalMeshComponent* Comp, const FString& MeshName, const FString& TextureName)
{
	USkeletalMesh* Mesh = MeshName.IsEmpty() ? nullptr : LoadAsset<USkeletalMesh>(TEXT("Meshes"), MeshName);
	Comp->SetSkeletalMesh(Mesh);
	Comp->SetVisibility(Mesh != nullptr);
	if (!Mesh) return;
	Comp->SetLeaderPoseComponent(GetBody(), true);

	UTexture* Tex = LoadAsset<UTexture>(TEXT("Textures"), TextureName);
	UMaterialInterface* Opaque = LoadAsset<UMaterialInterface>(TEXT("Materials"), TEXT("M_CharPart"));
	UMaterialInterface* Masked = LoadAsset<UMaterialInterface>(TEXT("Materials"), TEXT("M_CharPartMasked"));
	const TArray<FName> Slots = Comp->GetMaterialSlotNames();
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		// Sleeves and pant legs are alpha-masked: their length comes from the texture.
		const FString Slot = Slots[i].ToString();
		UMaterialInterface* Parent = (Slot.Contains(TEXT("Sleeve")) || Slot.Contains(TEXT("Legs"))) ? Masked : Opaque;
		if (!Parent) continue;
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Parent, Comp);
		if (Tex) Mid->SetTextureParameterValue(TEXT("Tex"), Tex);
		Comp->SetMaterial(i, Mid);
	}
}

void UCharacterAppearanceComponent::SetFaceIndex(UMaterialInstanceDynamic* Mid, int32 Variant)
{
	if (Mid) Mid->SetScalarParameterValue(TEXT("Index"), static_cast<float>(Variant - 1));
}

void UCharacterAppearanceComponent::SetupFace()
{
	USkeletalMesh* Mesh = LoadAsset<USkeletalMesh>(TEXT("Meshes"), TEXT("SK_Face"));
	FaceComp->SetSkeletalMesh(Mesh);
	FaceComp->SetVisibility(Mesh != nullptr);
	if (!Mesh) return;
	FaceComp->SetLeaderPoseComponent(GetBody(), true);

	UMaterialInterface* FaceMat = LoadAsset<UMaterialInterface>(TEXT("Materials"), TEXT("M_CharFace"));
	if (!FaceMat) return;
	EyesMid = MouthMid = BrowsMid = nullptr;
	const TArray<FName> Slots = FaceComp->GetMaterialSlotNames();
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		const FString Slot = Slots[i].ToString();
		FString Feature; int32 Cells = 1; int32 Variant = 1;
		if (Slot.Contains(TEXT("Eyes")))       { Feature = TEXT("Face_Eyes");  Cells = EyeCells;   Variant = Resolved.Eyes; }
		else if (Slot.Contains(TEXT("Mouth"))) { Feature = TEXT("Face_Mouth"); Cells = MouthCells; Variant = Resolved.Mouth; }
		else if (Slot.Contains(TEXT("Brows"))) { Feature = TEXT("Face_Brows"); Cells = BrowCells;  Variant = Resolved.Brows; }
		else if (Slot.Contains(TEXT("Nose")))  { Feature = TEXT("Face_Nose");  Cells = NoseCells;  Variant = (bMan ? 0 : 4) + Resolved.SkinTone; }
		else continue;

		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(FaceMat, FaceComp);
		if (UTexture* Tex = LoadAsset<UTexture>(TEXT("Textures"), Feature)) Mid->SetTextureParameterValue(TEXT("Tex"), Tex);
		Mid->SetScalarParameterValue(TEXT("Cells"), static_cast<float>(Cells));
		SetFaceIndex(Mid, Variant);
		FaceComp->SetMaterial(i, Mid);
		if (Feature == TEXT("Face_Eyes")) EyesMid = Mid;
		else if (Feature == TEXT("Face_Mouth")) MouthMid = Mid;
		else if (Feature == TEXT("Face_Brows")) BrowsMid = Mid;
	}
}

void UCharacterAppearanceComponent::FitToCapsule(USkeletalMeshComponent* Body, USkeletalMesh* Mesh)
{
	if (TargetHeight < 0.f) return;
	const FBox Box = Mesh->GetImportedBounds().GetBox();   // rest pose, mesh space (cm)
	const float MeshHeight = Box.Max.Z - Box.Min.Z;
	if (MeshHeight <= KINDA_SMALL_NUMBER) return;

	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const float HalfHeight = Capsule ? Capsule->GetUnscaledCapsuleHalfHeight() : 88.f;
	const float Wanted = TargetHeight > 0.f ? TargetHeight : 2.f * HalfHeight;
	const float Scale = Wanted / MeshHeight;

	Body->SetRelativeScale3D(FVector(Scale));
	FVector Loc = Body->GetRelativeLocation();
	Loc.Z = -HalfHeight - Box.Min.Z * Scale;   // feet on the bottom of the capsule
	Body->SetRelativeLocation(Loc);
}

bool UCharacterAppearanceComponent::ApplyAppearance(const FString& SeedKey, bool bMaleIfFromGender)
{
	USkeletalMeshComponent* Body = GetBody();
	if (!bUseModularCharacter || !Body) return false;

	// Every random value is drawn every time, in a fixed order, so setting one part by hand doesn't reshuffle the rest.
	FRandomStream Rng(GetTypeHash(SeedKey));
	const int32 RSkin = Rng.RandRange(1, 4), ROutfit = Rng.RandRange(1, 4), RPants = Rng.RandRange(1, 4);
	const int32 RHair = Rng.RandRange(1, 8), REyes = Rng.RandRange(1, 7), RBrows = Rng.RandRange(1, 5);
	const int32 RestMouths[] = { 1, 2, 6 };
	const int32 RMouth = RestMouths[Rng.RandRange(0, 2)];

	Resolved = Appearance;
	auto Pick = [](int32 Set, int32 Random) { return Set > 0 ? Set : Random; };
	Resolved.SkinTone = Pick(Appearance.SkinTone, RSkin);
	Resolved.Outfit = Pick(Appearance.Outfit, ROutfit);
	Resolved.Pants = Pick(Appearance.Pants, RPants);
	Resolved.Hair = Pick(Appearance.Hair, RHair);
	Resolved.Eyes = Pick(Appearance.Eyes, REyes);
	Resolved.Mouth = Pick(Appearance.Mouth, RMouth);
	Resolved.Brows = Pick(Appearance.Brows, RBrows);
	bMan = Appearance.Body == ECharacterBodyType::Man || (Appearance.Body == ECharacterBodyType::FromGender && bMaleIfFromGender);
	Resolved.Body = bMan ? ECharacterBodyType::Man : ECharacterBodyType::Woman;

	USkeletalMesh* BodyMesh = LoadAsset<USkeletalMesh>(TEXT("Meshes"), bMan ? TEXT("SK_Body_M") : TEXT("SK_Body_F"));
	if (!BodyMesh) return false; // assets not imported yet: keep the Blueprint's mesh
	Body->SetSkeletalMesh(BodyMesh);
	FitToCapsule(Body, BodyMesh);
	if (UMaterialInterface* SkinMat = LoadAsset<UMaterialInterface>(TEXT("Materials"), TEXT("M_CharSkin")))
	{
		UMaterialInstanceDynamic* Skin = UMaterialInstanceDynamic::Create(SkinMat, Body);
		Skin->SetVectorParameterValue(TEXT("Color"), FLinearColor(FColor::FromHex(SkinHex[Resolved.SkinTone - 1])));
		for (int32 i = 0; i < Body->GetNumMaterials(); ++i) Body->SetMaterial(i, Skin);
	}

	if (!OutfitComp) OutfitComp = MakePart(TEXT("Outfit"));
	if (!PantsComp) PantsComp = MakePart(TEXT("Pants"));
	if (!FaceComp) FaceComp = MakePart(TEXT("Face"));
	if (!HairComp) HairComp = MakePart(TEXT("Hair"));

	SetPart(OutfitComp, bMan ? TEXT("SK_Top_M") : TEXT("SK_Dress_F"),
		FString::Printf(TEXT("%s_%d"), bMan ? TEXT("Top_M") : TEXT("Dress_F"), Resolved.Outfit));
	SetPart(PantsComp, bMan ? TEXT("SK_Pants_M") : FString(), FString::Printf(TEXT("Pants_M_%d"), Resolved.Pants));
	SetPart(HairComp, FString::Printf(TEXT("SK_Hair_%d"), Resolved.Hair), FString::Printf(TEXT("Hair_%d"), Resolved.Hair));
	SetupFace();

	// The old /Game/NPCs animations don't fit this skeleton.
	if (UCharacterAnimComponent* Anim = GetOwner()->FindComponentByClass<UCharacterAnimComponent>())
	{
		Anim->UseAnimationSet(ContentRoot + TEXT("/Anims/A_Char_"));
	}

	ShownEyes = Resolved.Eyes; ShownMouth = Resolved.Mouth; ShownBrowsUp = 0.f;
	BlinkT = -1.f; NextBlinkIn = FMath::FRandRange(BlinkIntervalMin, BlinkIntervalMax);
	bApplied = true;
	SetComponentTickEnabled(true);
	return true;
}

void UCharacterAppearanceComponent::TalkForText(const FString& Text)
{
	TArray<FString> Words;
	Text.ParseIntoArrayWS(Words);
	TalkFor(FMath::Clamp(Words.Num() * TalkSecondsPerWord, TalkMinSeconds, TalkMaxSeconds));
}

void UCharacterAppearanceComponent::TalkFor(float Seconds)
{
	TalkLeft = FMath::Max(TalkLeft, Seconds);
}

void UCharacterAppearanceComponent::StopTalking()
{
	TalkLeft = 0.f;
}

void UCharacterAppearanceComponent::SetMorph(FName Morph, float Value)
{
	// Set on the face and on the leader body: followers take their morphs from the leader in some engine paths.
	if (FaceComp) FaceComp->SetMorphTarget(Morph, Value, false);
	if (USkeletalMeshComponent* Body = GetBody()) Body->SetMorphTarget(Morph, Value, false);
}

void UCharacterAppearanceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bApplied || !FaceComp) return;

	const UCharacterAnimComponent* Anim = GetOwner()->FindComponentByClass<UCharacterAnimComponent>();
	const FExpression Exp = Anim ? ExpressionFor(Anim->GetCurrentEmote(), Anim->IsThinking()) : FExpression();

	// Mouth: the emote's (or the resting one); while talking, the open mouth opening and closing at random.
	int32 Mouth = Exp.Mouth > 0 ? Exp.Mouth : Resolved.Mouth;
	if (TalkLeft > 0.f)
	{
		TalkLeft -= DeltaTime;
		if (Mouth != 3 && Mouth != 4) Mouth = TalkMouth;
		MouthTimer -= DeltaTime;
		if (MouthTimer <= 0.f)
		{
			MouthTimer = TalkMouthInterval * FMath::FRandRange(0.7f, 1.4f);
			MouthCloseTarget = FMath::FRand() < 0.2f ? 0.95f : FMath::FRandRange(0.1f, 0.8f);
		}
	}
	else
	{
		MouthCloseTarget = 0.f;
	}
	MouthClose = FMath::FInterpTo(MouthClose, MouthCloseTarget, DeltaTime, 30.f);

	// Eyes: blink = squash shut, swap to the drawn closed eyes for the middle, open again.
	int32 Eyes = Exp.Eyes > 0 ? Exp.Eyes : Resolved.Eyes;
	float Blink = 0.f;
	if (Exp.Eyes == 0)
	{
		if (BlinkT < 0.f)
		{
			NextBlinkIn -= DeltaTime;
			if (NextBlinkIn <= 0.f) BlinkT = 0.f;
		}
		else
		{
			BlinkT += DeltaTime;
			const float U = BlinkT / BlinkDuration;
			if (U < 0.4f)      Blink = U / 0.4f * 0.8f;
			else if (U < 0.7f) Eyes = ClosedEyes;
			else if (U < 1.f)  Blink = (1.f - U) / 0.3f * 0.8f;
			else
			{
				BlinkT = -1.f;
				NextBlinkIn = FMath::FRandRange(BlinkIntervalMin, FMath::Max(BlinkIntervalMin, BlinkIntervalMax));
			}
		}
	}

	if (Eyes != ShownEyes) { SetFaceIndex(EyesMid, Eyes); ShownEyes = Eyes; }
	if (Mouth != ShownMouth) { SetFaceIndex(MouthMid, Mouth); ShownMouth = Mouth; }
	ShownBrowsUp = FMath::FInterpTo(ShownBrowsUp, Exp.BrowsUp, DeltaTime, 12.f);
	SetMorph(TEXT("Blink"), Blink);
	SetMorph(TEXT("MouthClose"), MouthClose);
	SetMorph(TEXT("BrowsUp"), ShownBrowsUp);
}
