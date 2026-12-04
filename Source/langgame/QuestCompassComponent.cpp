#include "QuestCompassComponent.h"

#include "Character_NPC.h"
#include "QuestSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

UQuestCompassComponent::UQuestCompassComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork; // after the player has moved this frame
	SetUsingAbsoluteRotation(true);                     // the arrow turns to the NPC, not with the player
	SetUsingAbsoluteScale(true);
}

void UQuestCompassComponent::BeginPlay()
{
	Super::BeginPlay();

	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!Cylinder || !Cone)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Compass] engine basic shapes not found; no quest arrow."));
		return;
	}
	Material = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;

	auto MakePart = [this](const TCHAR* Name, UStaticMesh* Mesh) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(GetOwner(), Name);
		Part->SetStaticMesh(Mesh);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetCastShadow(false);
		Part->SetGenerateOverlapEvents(false);
		if (Material)
		{
			Part->SetMaterial(0, Material);
		}
		Part->SetupAttachment(this);
		Part->RegisterComponent();
		return Part;
	};
	// The basic shapes are 100 cm tall along +Z; pitch -90 lays them along +X, the direction the arrow points.
	// Shaft: 40 cm long, 12 cm wide, centred on the component. Head: 35 cm long, 30 cm wide, in front of the shaft.
	Shaft = MakePart(TEXT("QuestCompassShaft"), Cylinder);
	Shaft->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	Shaft->SetRelativeScale3D(FVector(0.12f, 0.12f, 0.4f));
	Shaft->SetRelativeLocation(FVector(-5.f, 0.f, 0.f));
	Head = MakePart(TEXT("QuestCompassHead"), Cone);
	Head->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	Head->SetRelativeScale3D(FVector(0.3f, 0.3f, 0.35f));
	Head->SetRelativeLocation(FVector(32.f, 0.f, 0.f));

	SetShown(false);
}

ACharacter_NPC* UQuestCompassComponent::FindNPC(ACharacter_NPC* Cached, const FString& Id)
{
	if (IsValid(Cached))
	{
		return Cached;
	}
	// The quest's NPC pointers are empty after loading a save: find the NPC by its id (remembered, not searched every frame).
	if (LastFoundId == Id && LastFound.IsValid())
	{
		return LastFound.Get();
	}
	for (TActorIterator<ACharacter_NPC> It(GetWorld()); It; ++It)
	{
		if (It->GetNPCId() == Id)
		{
			LastFound = *It;
			LastFoundId = Id;
			return *It;
		}
	}
	return nullptr;
}

ACharacter_NPC* UQuestCompassComponent::FindNextNPC(bool& bReporting)
{
	bReporting = false;
	UQuestSubsystem* Quests = GetWorld() ? GetWorld()->GetSubsystem<UQuestSubsystem>() : nullptr;
	FNPCQuest Quest;
	if (!Quests || !Quests->GetCurrentQuest(Quest))
	{
		return nullptr;
	}
	if (Quest.bOffered && Quest.State == ENPCQuestState::Assigned)
	{
		return FindNPC(Quest.Target, Quest.TargetId);
	}
	bReporting = Quest.State == ENPCQuestState::InformationGathered;
	return FindNPC(Quest.Giver, Quest.GiverId); // not handed over yet, or the answer is in: go to the giver
}

void UQuestCompassComponent::SetShown(bool bShow)
{
	if (Shaft) Shaft->SetVisibility(bShow);
	if (Head) Head->SetVisibility(bShow);
}

void UQuestCompassComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Shaft || !Head)
	{
		return;
	}
	Age += DeltaTime;

	bool bReporting = false;
	ACharacter_NPC* NPC = FindNextNPC(bReporting);
	const FVector From = GetComponentLocation();
	FVector ToNPC = NPC ? NPC->GetActorLocation() - From : FVector::ZeroVector;
	ToNPC.Z = 0.f;
	const AActor* Owner = GetOwner();
	const float Distance = (NPC && Owner) ? FVector::Dist2D(Owner->GetActorLocation(), NPC->GetActorLocation()) : 0.f;
	if (!NPC || Distance < HideWithin || ToNPC.IsNearlyZero())
	{
		SetShown(false);
		bHasYaw = false;
		return;
	}
	SetShown(true);

	// Turn smoothly toward the NPC (the shortest way round), bob up and down and pulse gently so it catches the eye.
	const float TargetYaw = ToNPC.Rotation().Yaw;
	CurrentYaw = bHasYaw ? CurrentYaw + FMath::FindDeltaAngleDegrees(CurrentYaw, TargetYaw) * FMath::Min(1.f, DeltaTime * 8.f) : TargetYaw;
	bHasYaw = true;
	SetWorldRotation(FRotator(0.f, CurrentYaw, 0.f));
	Shaft->SetRelativeLocation(FVector(-5.f, 0.f, FMath::Sin(Age * 3.f) * 6.f));
	Head->SetRelativeLocation(FVector(32.f, 0.f, FMath::Sin(Age * 3.f) * 6.f));
	SetWorldScale3D(FVector(ArrowScale * (1.f + 0.06f * FMath::Sin(Age * 5.f))));

	if (Material)
	{
		Material->SetVectorParameterValue(TEXT("Color"), bReporting ? ReportColour : AskColour);
	}
}
