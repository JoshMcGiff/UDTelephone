#include "CharacterSelectWidget.h"
#include "GameSoundSubsystem.h"
#include "CharacterAppearanceComponent.h"
#include "LangTextButton.h"
#include "LangUIStyle.h"
#include "Animation/AnimSequenceBase.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SizeBox.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

// ---------------------------------------------------------------------------
// Live portrait
// ---------------------------------------------------------------------------

ACharacterPreview::ACharacterPreview()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	// The models face +X and are centred on their origin (about 100 units tall).
	Model = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Model"));
	Model->SetupAttachment(RootComponent);
	Model->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Model->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; // Only a capture sees it.

	Appearance = CreateDefaultSubobject<UCharacterAppearanceComponent>(TEXT("Appearance"));
	Appearance->TargetHeight = 88.f; // Room above for the hair.

	Backdrop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Backdrop"));
	Backdrop->SetupAttachment(RootComponent);
	Backdrop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Backdrop->SetCastShadow(false);
	Backdrop->SetRelativeLocation(FVector(-120.f, 0.f, 0.f));
	Backdrop->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f)); // The engine plane faces +Z; turn it to face the camera.
	Backdrop->SetRelativeScale3D(FVector(6.f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PlaneMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (Plane.Succeeded())
	{
		Backdrop->SetStaticMesh(Plane.Object);
	}
	if (PlaneMaterial.Succeeded())
	{
		Backdrop->SetMaterial(0, PlaneMaterial.Object);
	}

	// Its own key light, so the face is lit whichever way the level's sun points.
	UPointLightComponent* Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(RootComponent);
	Light->SetRelativeLocation(FVector(180.f, -70.f, 90.f));
	Light->SetAttenuationRadius(700.f);
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(12.f);
	Light->SetCastShadows(false);

	// Softer light from the other side, so shadows don't go black.
	UPointLightComponent* FillLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FillLight"));
	FillLight->SetupAttachment(RootComponent);
	FillLight->SetRelativeLocation(FVector(180.f, 130.f, 10.f));
	FillLight->SetAttenuationRadius(700.f);
	FillLight->SetIntensityUnits(ELightUnits::Candelas);
	FillLight->SetIntensity(7.f);
	FillLight->SetCastShadows(false);

	Capture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Capture"));
	Capture->SetupAttachment(RootComponent);
	Capture->SetRelativeLocation(FVector(185.f, 0.f, 0.f));
	Capture->SetRelativeRotation(FRotator(0.f, 180.f, 0.f));
	Capture->FOVAngle = 30.f;
	Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->bCaptureEveryFrame = true;
	Capture->ShowFlags.SetFog(false);
	Capture->ShowFlags.SetAtmosphere(false);
	Capture->ShowFlags.SetMotionBlur(false);
	// Fixed exposure: otherwise the capture adapts to its own brightness and the portraits drift.
	Capture->PostProcessSettings.bOverride_AutoExposureMinBrightness = true;
	Capture->PostProcessSettings.bOverride_AutoExposureMaxBrightness = true;
	Capture->PostProcessSettings.AutoExposureMinBrightness = 1.f;
	Capture->PostProcessSettings.AutoExposureMaxBrightness = 1.f;
}

UTextureRenderTarget2D* ACharacterPreview::Show(ECharacterBody Body)
{
	FCharacterAppearance Look = Appearance->Appearance;
	Look.Body = Body == ECharacterBody::Man ? ECharacterBodyType::Man : ECharacterBodyType::Woman;
	return ShowLook(Look);
}

UTextureRenderTarget2D* ACharacterPreview::ShowLook(const FCharacterAppearance& Look)
{
	// The same seed as the player, so any part left at 0 shows what they would get.
	Appearance->Appearance = Look;
	if (Appearance->ApplyAppearance(TEXT("Player"), Look.Body == ECharacterBodyType::Man))
	{
		FVector ModelLocation = Model->GetRelativeLocation();
		ModelLocation.Z = -50.f; // Feet near the bottom of the picture (ApplyAppearance re-fits it every time).
		Model->SetRelativeLocation(ModelLocation);
		if (!Model->IsPlaying())
		{
			const ECharacterBody Body = Look.Body == ECharacterBodyType::Man ? ECharacterBody::Man : ECharacterBody::Woman;
			if (UAnimSequenceBase* Idle = UCharacterAnimComponent::BodyAnim(Body, TEXT("Idle")).LoadSynchronous())
			{
				Model->PlayAnimation(Idle, true);
			}
		}
	}
	if (Target)
	{
		return Target; // Already set up: only the look changed.
	}
	if (UMaterialInstanceDynamic* Paint = Backdrop->CreateDynamicMaterialInstance(0))
	{
		Paint->SetVectorParameterValue(TEXT("Color"), FLinearColor(FColor(0xBF, 0xE3, 0xF0)));
	}

	Target = NewObject<UTextureRenderTarget2D>(this);
	Target->RenderTargetFormat = RTF_RGBA8_SRGB;
	Target->ClearColor = FLinearColor::Black;
	Target->InitAutoFormat(512, 576);
	Target->UpdateResourceImmediate(true);
	Capture->TextureTarget = Target;
	Capture->ShowOnlyActorComponents(this);
	return Target;
}

// ---------------------------------------------------------------------------
// Picker
// ---------------------------------------------------------------------------

// See ULanguageSelectWidget::RebuildWidget for why the layout is built here.
TSharedRef<SWidget> UCharacterSelectWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildLayout();
	}
	return Super::RebuildWidget();
}

void UCharacterSelectWidget::NativeDestruct()
{
	for (ACharacterPreview* Preview : Previews)
	{
		if (IsValid(Preview))
		{
			Preview->Destroy();
		}
	}
	Previews.Reset();
	Super::NativeDestruct();
}

// ---------------------------------------------------------------------------
// Options
// ---------------------------------------------------------------------------

namespace
{
	// Resting mouths only: 3 and 4 are the open talking mouths.
	const int32 MouthOptions[] = { 1, 2, 5, 6 };
	const TCHAR* GenderNames[] = { TEXT("Woman"), TEXT("Man"), TEXT("Non-binary") };
	const TCHAR* StyleNames[] = { TEXT("Dress"), TEXT("Top & trousers") };
}

int32 UCharacterSelectWidget::OptionCount(ERow Row)
{
	switch (Row)
	{
	case RowGender: return 3;
	case RowStyle:  return 2;
	case RowSkin:   return 4;
	case RowHair:   return 8;
	case RowEyes:   return 7; // 8 is the drawn closed eyes (blinking)
	case RowBrows:  return 5;
	case RowMouth:  return UE_ARRAY_COUNT(MouthOptions);
	case RowOutfit: return 4;
	case RowPants:  return 4;
	default:        return 1;
	}
}

bool UCharacterSelectWidget::IsManBody() const
{
	switch (static_cast<ECharacterGender>(Values[RowGender]))
	{
	case ECharacterGender::Man:       return true;
	case ECharacterGender::NonBinary: return Values[RowStyle] == 1;
	default:                          return false;
	}
}

FCharacterAppearance UCharacterSelectWidget::MakeLook() const
{
	FCharacterAppearance Look;
	Look.Body = IsManBody() ? ECharacterBodyType::Man : ECharacterBodyType::Woman;
	Look.SkinTone = Values[RowSkin] + 1;
	Look.Hair = Values[RowHair] + 1;
	Look.Eyes = Values[RowEyes] + 1;
	Look.Brows = Values[RowBrows] + 1;
	Look.Mouth = MouthOptions[Values[RowMouth]];
	Look.Outfit = Values[RowOutfit] + 1;
	Look.Pants = Values[RowPants] + 1;
	return Look;
}

void UCharacterSelectWidget::Step(ERow Row, int32 Delta)
{
	const int32 N = OptionCount(Row);
	Values[Row] = ((Values[Row] + Delta) % N + N) % N;
	UGameSoundSubsystem::Play(this, ELangSound::WordTap);
	Refresh();
}

void UCharacterSelectWidget::Randomise()
{
	// Everything but the gender: that's the player's to say.
	for (int32 Row = RowStyle; Row < RowCount; ++Row)
	{
		Values[Row] = FMath::RandRange(0, OptionCount(static_cast<ERow>(Row)) - 1);
	}
	UGameSoundSubsystem::Play(this, ELangSound::WordTap);
	Refresh();
}

void UCharacterSelectWidget::Refresh()
{
	const bool bMan = IsManBody();
	for (int32 Row = 0; Row < RowCount; ++Row)
	{
		if (!ValueTexts.IsValidIndex(Row) || !ValueTexts[Row])
		{
			continue;
		}
		FString Text;
		if (Row == RowGender)     Text = GenderNames[Values[Row]];
		else if (Row == RowStyle) Text = StyleNames[Values[Row]];
		else                      Text = FString::Printf(TEXT("%d / %d"), Values[Row] + 1, OptionCount(static_cast<ERow>(Row)));
		ValueTexts[Row]->SetText(FText::FromString(Text));
	}
	if (Rows.IsValidIndex(RowStyle) && Rows[RowStyle])
	{
		Rows[RowStyle]->SetVisibility(static_cast<ECharacterGender>(Values[RowGender]) == ECharacterGender::NonBinary
			? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (Rows.IsValidIndex(RowPants) && Rows[RowPants])
	{
		Rows[RowPants]->SetVisibility(bMan ? ESlateVisibility::Visible : ESlateVisibility::Collapsed); // the dress body has no trousers
	}
	if (OutfitLabel)
	{
		OutfitLabel->SetText(FText::FromString(bMan ? TEXT("Top") : TEXT("Dress")));
	}
	for (ACharacterPreview* Preview : Previews)
	{
		if (IsValid(Preview))
		{
			Preview->ShowLook(MakeLook());
		}
	}
}

// One row: label, <, value, >.
UWidget* UCharacterSelectWidget::MakeRow(ERow Row, const FString& Label)
{
	using namespace LangUI;
	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());

	USizeBox* LabelBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	LabelBox->SetWidthOverride(190.f);
	UTextBlock* LabelText = MakeText(WidgetTree, Label, 22, EWeight::Black);
	LabelBox->SetContent(LabelText);
	if (Row == RowOutfit)
	{
		OutfitLabel = LabelText;
	}
	if (UHorizontalBoxSlot* S = Line->AddChildToHorizontalBox(LabelBox))
	{
		S->SetVerticalAlignment(VAlign_Center);
	}

	TWeakObjectPtr<UCharacterSelectWidget> WeakThis(this);
	auto Arrow = [&](const TCHAR* Glyph, int32 Delta)
	{
		ULangTextButton* B = MakeButton(WidgetTree, Glyph, Gold, Ink, 22, 999.f, FMargin(16.f, 4.f));
		B->OnTapped = [WeakThis, Row, Delta](ULangTextButton*)
		{
			if (UCharacterSelectWidget* Self = WeakThis.Get())
			{
				Self->Step(Row, Delta);
			}
		};
		if (UHorizontalBoxSlot* S = Line->AddChildToHorizontalBox(B))
		{
			S->SetVerticalAlignment(VAlign_Center);
		}
	};

	Arrow(TEXT("<"), -1);
	USizeBox* ValueBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	ValueBox->SetWidthOverride(200.f);
	UTextBlock* Value = MakeText(WidgetTree, FString(), 22, EWeight::Bold);
	Value->SetJustification(ETextJustify::Center);
	ValueBox->SetContent(Value);
	ValueTexts[Row] = Value;
	if (UHorizontalBoxSlot* S = Line->AddChildToHorizontalBox(ValueBox))
	{
		S->SetVerticalAlignment(VAlign_Center);
	}
	Arrow(TEXT(">"), 1);

	Rows[Row] = Line;
	return Line;
}

// Layout: full-screen sky-coloured Border -> VerticalBox: title, subtitle, then [preview card | option rows + buttons].
void UCharacterSelectWidget::BuildLayout()
{
	using namespace LangUI;

	ValueTexts.SetNum(RowCount);
	Rows.SetNum(RowCount);
	Values[RowGender] = 0;
	for (int32 Row = RowStyle; Row < RowCount; ++Row)
	{
		Values[Row] = FMath::RandRange(0, OptionCount(static_cast<ERow>(Row)) - 1);
	}

	UBorder* Background = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Background->SetBrushColor(FLinearColor(FColor(0xBF, 0xE3, 0xF0)));
	Background->SetHorizontalAlignment(HAlign_Center);
	Background->SetVerticalAlignment(VAlign_Center);
	WidgetTree->RootWidget = Background;

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Background->SetContent(Column);

	if (UVerticalBoxSlot* TitleSlot = Column->AddChildToVerticalBox(MakeText(WidgetTree, TEXT("Create your character"), 40, EWeight::Black)))
	{
		TitleSlot->SetHorizontalAlignment(HAlign_Center);
	}
	if (UVerticalBoxSlot* SubtitleSlot = Column->AddChildToVerticalBox(
		MakeText(WidgetTree, TEXT("You'll keep this character until you reset your progress."), 18, EWeight::Bold, InkSoft)))
	{
		SubtitleSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 24.f));
		SubtitleSlot->SetHorizontalAlignment(HAlign_Center);
	}

	UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* BodySlot = Column->AddChildToVerticalBox(Body))
	{
		BodySlot->SetHorizontalAlignment(HAlign_Center);
	}

	// Live preview, high above the level.
	if (UWorld* World = GetWorld())
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		if (ACharacterPreview* Preview = World->SpawnActor<ACharacterPreview>(FVector(0.f, 0.f, 50000.f), FRotator::ZeroRotator, Params))
		{
			Previews.Add(Preview);
			FSlateBrush Portrait = Rounded(FLinearColor::White, Radius(18.f));
			Portrait.SetResourceObject(Preview->ShowLook(MakeLook()));
			Portrait.ImageSize = FVector2D(384.f, 432.f);
			UImage* Picture = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
			Picture->SetBrush(Portrait);
			UBorder* PreviewCard = MakeBox(WidgetTree, Cream, 24.f, FMargin(14.f), CreamEdge, 4.f);
			PreviewCard->SetContent(Picture);
			if (UHorizontalBoxSlot* S = Body->AddChildToHorizontalBox(PreviewCard))
			{
				S->SetPadding(FMargin(0.f, 0.f, 28.f, 0.f));
				S->SetVerticalAlignment(VAlign_Center);
			}
		}
	}

	UBorder* Panel = MakeBox(WidgetTree, Cream, 24.f, FMargin(24.f, 18.f), CreamEdge, 4.f);
	UVerticalBox* Options = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Panel->SetContent(Options);
	if (UHorizontalBoxSlot* S = Body->AddChildToHorizontalBox(Panel))
	{
		S->SetVerticalAlignment(VAlign_Center);
	}

	const TPair<ERow, const TCHAR*> RowLabels[] = {
		{ RowGender, TEXT("Gender") }, { RowStyle, TEXT("Body style") }, { RowSkin, TEXT("Skin") }, { RowHair, TEXT("Hair") },
		{ RowEyes, TEXT("Eyes") }, { RowBrows, TEXT("Eyebrows") }, { RowMouth, TEXT("Mouth") }, { RowOutfit, TEXT("Top") },
		{ RowPants, TEXT("Trousers") },
	};
	for (const TPair<ERow, const TCHAR*>& R : RowLabels)
	{
		if (UVerticalBoxSlot* S = Options->AddChildToVerticalBox(MakeRow(R.Key, R.Value)))
		{
			S->SetPadding(FMargin(0.f, 5.f));
		}
	}

	// Randomise | Start
	UHorizontalBox* Buttons = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* S = Options->AddChildToVerticalBox(Buttons))
	{
		S->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
		S->SetHorizontalAlignment(HAlign_Center);
	}
	TWeakObjectPtr<UCharacterSelectWidget> WeakThis(this);
	ULangTextButton* RandomButton = MakeButton(WidgetTree, TEXT("Randomise"), Gold, Ink, 22);
	RandomButton->OnTapped = [WeakThis](ULangTextButton*)
	{
		if (UCharacterSelectWidget* Self = WeakThis.Get())
		{
			Self->Randomise();
		}
	};
	if (UHorizontalBoxSlot* S = Buttons->AddChildToHorizontalBox(RandomButton))
	{
		S->SetPadding(FMargin(0.f, 0.f, 14.f, 0.f));
	}
	ULangTextButton* StartButton = MakeButton(WidgetTree, TEXT("Start"), Green, GreenInk, 22);
	StartButton->OnTapped = [WeakThis](ULangTextButton*)
	{
		UCharacterSelectWidget* Self = WeakThis.Get();
		if (Self && Self->OnCharacterPicked)
		{
			UGameSoundSubsystem::Play(Self, ELangSound::MenuOpen);
			Self->OnCharacterPicked(static_cast<ECharacterGender>(Self->Values[RowGender]), Self->MakeLook());
		}
	};
	Buttons->AddChildToHorizontalBox(StartButton);

	if (UVerticalBoxSlot* CreditSlot = Column->AddChildToVerticalBox(MakeCredits(WidgetTree)))
	{
		CreditSlot->SetPadding(FMargin(0.f, 36.f, 0.f, 0.f));
		CreditSlot->SetHorizontalAlignment(HAlign_Center);
	}

	Refresh();
}
