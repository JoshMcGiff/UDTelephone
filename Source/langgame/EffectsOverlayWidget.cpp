#include "EffectsOverlayWidget.h"
#include "LangUIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "Rendering/DrawElements.h"

namespace EffectsStyle
{
	constexpr float FlightSeconds = 0.75f;
	constexpr float RocketSeconds = 0.4f;

	const FLinearColor Fireworks[] = {
		FLinearColor(FColor(0xFF, 0xC8, 0x2E)), FLinearColor(FColor(0xFF, 0x6B, 0x8B)), FLinearColor(FColor(0x4F, 0xB4, 0xF5)),
		FLinearColor(FColor(0x5F, 0xCF, 0x73)), FLinearColor(FColor(0xB4, 0x7B, 0xF0)),
	};

	FVector2D RandomDirection()
	{
		const float Angle = FMath::FRandRange(0.f, 2.f * PI);
		return FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
	}
}

FVector2D UEffectsOverlayWidget::FFlight::At(float T) const
{
	const float U = 1.f - T;
	return Start * (U * U) + Control * (2.f * U * T) + End * (T * T);
}

TSharedRef<SWidget> UEffectsOverlayWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		Dot.DrawAs = ESlateBrushDrawType::RoundedBox;
		Dot.TintColor = FSlateColor(FLinearColor::White);
		Dot.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;

		UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		WidgetTree->RootWidget = Root;

		UBorder* Box = LangUI::MakeBox(WidgetTree, LangUI::Gold, 26.f, FMargin(38.f, 16.f), LangUI::GoldEdge, 4.f);
		BannerLabel = LangUI::MakeText(WidgetTree, FString(), 36, LangUI::EWeight::Black);
		Box->SetContent(BannerLabel);
		Box->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		Box->SetVisibility(ESlateVisibility::Collapsed);
		Banner = Box;
		if (UOverlaySlot* BannerSlot = Root->AddChildToOverlay(Box))
		{
			BannerSlot->SetHorizontalAlignment(HAlign_Center);
			BannerSlot->SetVerticalAlignment(VAlign_Bottom);
			BannerSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 150.f)); // Below the characters' faces.
		}
	}
	return Super::RebuildWidget();
}

void UEffectsOverlayWidget::FlyTo(const UWidget* From, const UWidget* To, const FLinearColor& Color, TFunction<void()> OnArrive)
{
	const FGeometry& Screen = GetCachedGeometry();
	if (!From || !To || Screen.GetLocalSize().IsNearlyZero())
	{
		return;
	}
	auto CentreOf = [&Screen](const UWidget* Widget)
	{
		const FGeometry& Geometry = Widget->GetCachedGeometry();
		return FVector2D(Screen.AbsoluteToLocal(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * 0.5f)));
	};

	FFlight Flight;
	Flight.Start = CentreOf(From);
	Flight.End = CentreOf(To);
	// Bow upwards and a little sideways, so several words tapped in a row don't follow the same line.
	Flight.Control = (Flight.Start + Flight.End) * 0.5f + FVector2D(FMath::FRandRange(-60.f, 60.f), -FMath::FRandRange(90.f, 150.f));
	Flight.Color = Color;
	Flight.Head = Flight.Start;
	Flight.OnArrive = MoveTemp(OnArrive);

	Explode(Flight.Start, Color, 12, 190.f, 0.45f, 0.f);
	Flights.Add(MoveTemp(Flight));
}

void UEffectsOverlayWidget::Celebrate(const FString& BannerText, float Seconds)
{
	const FVector2D Size = FVector2D(GetCachedGeometry().GetLocalSize());
	if (!Size.IsNearlyZero())
	{
		constexpr int32 Count = 9;
		for (int32 i = 0; i < Count; ++i)
		{
			FRocket Rocket;
			// Alternate sides, so the bursts frame the two characters rather than cover them.
			const float Across = (i % 2 == 0) ? FMath::FRandRange(0.08f, 0.38f) : FMath::FRandRange(0.62f, 0.92f);
			Rocket.Burst = FVector2D(Size.X * Across, Size.Y * FMath::FRandRange(0.12f, 0.42f));
			Rocket.Start = FVector2D(Rocket.Burst.X + FMath::FRandRange(-70.f, 70.f), Size.Y * 1.02f);
			Rocket.Head = Rocket.Start;
			Rocket.Color = EffectsStyle::Fireworks[i % UE_ARRAY_COUNT(EffectsStyle::Fireworks)];
			// The last burst leaves time for its sparks before the celebration ends.
			Rocket.Age = -(Seconds * 0.6f) * i / Count;
			Rockets.Add(Rocket);
		}
	}

	if (Banner && BannerLabel)
	{
		BannerLabel->SetText(FText::FromString(BannerText));
		BannerAge = 0.f;
		BannerSeconds = Seconds;
		Banner->SetRenderOpacity(0.f);
		Banner->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
}

void UEffectsOverlayWidget::Emit(const FVector2D& Pos, const FVector2D& Velocity, const FLinearColor& Color, float Size, float Life, float Gravity, float Drag, float Streak)
{
	FParticle& P = Particles.AddDefaulted_GetRef();
	P.Pos = Pos;
	P.Velocity = Velocity;
	P.Color = Color;
	P.Size = Size;
	P.Life = Life;
	P.Gravity = Gravity;
	P.Drag = Drag;
	P.Streak = Streak;
}

void UEffectsOverlayWidget::Explode(const FVector2D& Pos, const FLinearColor& Color, int32 Count, float Speed, float Life, float Gravity, float Streak)
{
	for (int32 i = 0; i < Count; ++i)
	{
		const FLinearColor Tint = FMath::Lerp(Color, EffectsStyle::Fireworks[0], FMath::FRandRange(0.f, 0.35f));
		Emit(Pos, EffectsStyle::RandomDirection() * Speed * FMath::FRandRange(0.3f, 1.f), Tint, FMath::FRandRange(8.f, 14.f),
			Life * FMath::FRandRange(0.6f, 1.f), Gravity, 1.8f, Streak);
	}
}

void UEffectsOverlayWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const float Dt = FMath::Min(InDeltaTime, 0.05f); // A hitch shouldn't make everything jump.

	constexpr float EmitSpacing = 5.f; // Distance between sparkles along a path, so trails have no gaps at low frame rates.
	TArray<TFunction<void()>> Arrived;

	for (int32 i = Flights.Num() - 1; i >= 0; --i)
	{
		FFlight& Flight = Flights[i];
		Flight.Age += Dt;
		const float T = FMath::Clamp(Flight.Age / EffectsStyle::FlightSeconds, 0.f, 1.f);
		const FVector2D From = Flight.Head;
		Flight.Head = Flight.At(T * T * (3.f - 2.f * T)); // Eases out of the word and into the bank.
		const int32 Sparkles = FMath::CeilToInt32(FVector2D::Distance(From, Flight.Head) / EmitSpacing);
		for (int32 n = 0; n < Sparkles; ++n)
		{
			const FLinearColor Tint = FMath::Lerp(Flight.Color, EffectsStyle::Fireworks[0], FMath::FRandRange(0.f, 0.7f));
			Emit(FMath::Lerp(From, Flight.Head, (n + 1.f) / Sparkles) + EffectsStyle::RandomDirection() * FMath::FRandRange(0.f, 6.f),
				EffectsStyle::RandomDirection() * FMath::FRandRange(5.f, 50.f), Tint, FMath::FRandRange(7.f, 14.f), FMath::FRandRange(0.3f, 0.65f), 40.f, 1.f);
		}
		if (T >= 1.f)
		{
			Explode(Flight.End, Flight.Color, 24, 260.f, 0.6f, 120.f);
			if (Flight.OnArrive)
			{
				Arrived.Add(MoveTemp(Flight.OnArrive));
			}
			Flights.RemoveAt(i);
		}
	}

	for (int32 i = Rockets.Num() - 1; i >= 0; --i)
	{
		FRocket& Rocket = Rockets[i];
		Rocket.Age += Dt;
		if (Rocket.Age < 0.f)
		{
			continue;
		}
		const float T = FMath::Clamp(Rocket.Age / EffectsStyle::RocketSeconds, 0.f, 1.f);
		const FVector2D From = Rocket.Head;
		Rocket.Head = FMath::Lerp(Rocket.Start, Rocket.Burst, 1.f - (1.f - T) * (1.f - T)); // Slows as it climbs.
		const int32 Sparkles = FMath::CeilToInt32(FVector2D::Distance(From, Rocket.Head) / (EmitSpacing * 2.f));
		for (int32 n = 0; n < Sparkles; ++n)
		{
			Emit(FMath::Lerp(From, Rocket.Head, (n + 1.f) / Sparkles), FVector2D(FMath::FRandRange(-14.f, 14.f), FMath::FRandRange(20.f, 60.f)),
				EffectsStyle::Fireworks[0], FMath::FRandRange(5.f, 9.f), FMath::FRandRange(0.2f, 0.4f), 60.f, 0.f);
		}
		if (T >= 1.f)
		{
			Explode(Rocket.Burst, Rocket.Color, 110, 640.f, 1.2f, 220.f, 0.09f);
			Explode(Rocket.Burst, FLinearColor::White, 24, 260.f, 0.5f, 60.f); // Bright core.
			Rockets.RemoveAt(i);
		}
	}

	for (int32 i = Particles.Num() - 1; i >= 0; --i)
	{
		FParticle& P = Particles[i];
		P.Age += Dt;
		if (P.Age >= P.Life)
		{
			Particles.RemoveAtSwap(i);
			continue;
		}
		P.Velocity *= FMath::Max(0.f, 1.f - P.Drag * Dt);
		P.Velocity.Y += P.Gravity * Dt;
		P.Pos += P.Velocity * Dt;
	}

	if (BannerSeconds > 0.f && Banner)
	{
		BannerAge += Dt;
		if (BannerAge >= BannerSeconds)
		{
			BannerSeconds = 0.f;
			Banner->SetVisibility(ESlateVisibility::Collapsed);
		}
		else
		{
			// Pops in with a small overshoot, fades out at the end.
			const float In = FMath::Clamp(BannerAge / 0.3f, 0.f, 1.f);
			const float Scale = FMath::Lerp(0.6f, 1.f, In) + 0.12f * FMath::Sin(In * PI);
			Banner->SetRenderScale(FVector2D(Scale, Scale));
			Banner->SetRenderOpacity(FMath::Min(In, FMath::Clamp((BannerSeconds - BannerAge) / 0.3f, 0.f, 1.f)));
		}
	}

	if (Particles.Num() > 0)
	{
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	// Last, as a callback may start another effect.
	for (const TFunction<void()>& Callback : Arrived)
	{
		Callback();
	}
}

int32 UEffectsOverlayWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled) + 1;

	auto DrawDot = [&](const FVector2D& Pos, float Size, const FLinearColor& Color, int32 DotLayer)
	{
		const FVector2f BoxSize(static_cast<float>(Size), static_cast<float>(Size));
		const FVector2f TopLeft = FVector2f(Pos) - BoxSize * 0.5f;
		FSlateDrawElement::MakeBox(OutDrawElements, DotLayer, AllottedGeometry.ToPaintGeometry(BoxSize, FSlateLayoutTransform(TopLeft)), &Dot,
			ESlateDrawEffect::None, Color);
	};
	for (const FParticle& P : Particles)
	{
		const float Left = 1.f - P.Age / P.Life;
		if (P.Streak > 0.f)
		{
			const FVector2D Tail = P.Pos - P.Velocity * P.Streak;
			TArray<FVector2f> Line = { FVector2f(Tail), FVector2f(P.Pos) };
			FSlateDrawElement::MakeLines(OutDrawElements, Layer + 1, AllottedGeometry.ToPaintGeometry(), MoveTemp(Line), ESlateDrawEffect::None,
				P.Color.CopyWithNewOpacity(FMath::Min(1.f, Left * 1.4f)), true, FMath::Max(1.5f, P.Size * 0.45f * Left));
		}
		DrawDot(P.Pos, P.Size * 2.6f * Left, P.Color.CopyWithNewOpacity(0.18f * Left), Layer); // Soft glow.
		DrawDot(P.Pos, P.Size * (0.4f + 0.6f * Left), P.Color.CopyWithNewOpacity(FMath::Min(1.f, Left * 1.6f)), Layer + 1);
	}
	for (const FFlight& Flight : Flights)
	{
		DrawDot(Flight.Head, 46.f, Flight.Color.CopyWithNewOpacity(0.25f), Layer + 2);
		DrawDot(Flight.Head, 26.f, EffectsStyle::Fireworks[0], Layer + 2);
		DrawDot(Flight.Head, 13.f, FLinearColor::White, Layer + 2);
	}
	return Layer + 2;
}
