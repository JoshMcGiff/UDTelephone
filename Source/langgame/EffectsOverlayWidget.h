#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "EffectsOverlayWidget.generated.h"

class UTextBlock;

/**
 * Full-screen particle effects drawn over the UI. Never takes clicks or focus. Created once by ALangGameHUD.
 *   FlyTo      - a glowing trail from one widget to another (a tapped word flying to the word bank).
 *   Celebrate  - fireworks and a banner (quest finished).
 *
 * The particles are plain round brushes painted in NativePaint, so no particle assets are needed.
 */
UCLASS()
class LANGGAME_API UEffectsOverlayWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Sends a trail from the centre of From to the centre of To. OnArrive runs when it gets there. */
	void FlyTo(const UWidget* From, const UWidget* To, const FLinearColor& Color, TFunction<void()> OnArrive = nullptr);

	/** Fireworks across the upper part of the screen for about Seconds, with a banner. */
	void Celebrate(const FString& BannerText, float Seconds);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	/** Positions are in this widget's local (DPI-scaled) units. */
	struct FParticle
	{
		FVector2D Pos = FVector2D::ZeroVector;
		FVector2D Velocity = FVector2D::ZeroVector;
		FLinearColor Color = FLinearColor::White;
		float Gravity = 0.f;
		/** Speed lost per second, as a fraction. */
		float Drag = 0.f;
		float Size = 6.f;
		/** Draws a line back along the path this many seconds long, instead of a dot (firework sparks). */
		float Streak = 0.f;
		float Age = 0.f;
		float Life = 1.f;
	};

	struct FFlight
	{
		FVector2D Start = FVector2D::ZeroVector;
		/** Pulls the path into an arc. */
		FVector2D Control = FVector2D::ZeroVector;
		FVector2D End = FVector2D::ZeroVector;
		FLinearColor Color = FLinearColor::White;
		float Age = 0.f;
		FVector2D Head = FVector2D::ZeroVector;
		TFunction<void()> OnArrive;

		FVector2D At(float T) const;
	};

	/** A firework: climbs from the bottom of the screen, then bursts. A negative Age is the wait before launch. */
	struct FRocket
	{
		FVector2D Start = FVector2D::ZeroVector;
		FVector2D Burst = FVector2D::ZeroVector;
		FVector2D Head = FVector2D::ZeroVector;
		FLinearColor Color = FLinearColor::White;
		float Age = 0.f;
	};

	void Emit(const FVector2D& Pos, const FVector2D& Velocity, const FLinearColor& Color, float Size, float Life, float Gravity, float Drag, float Streak = 0.f);
	void Explode(const FVector2D& Pos, const FLinearColor& Color, int32 Count, float Speed, float Life, float Gravity, float Streak = 0.f);

	TArray<FParticle> Particles;
	TArray<FFlight> Flights;
	TArray<FRocket> Rockets;
	FSlateBrush Dot;

	UPROPERTY()
	TObjectPtr<UWidget> Banner;
	UPROPERTY()
	TObjectPtr<UTextBlock> BannerLabel;
	float BannerAge = 0.f;
	float BannerSeconds = 0.f;
};
