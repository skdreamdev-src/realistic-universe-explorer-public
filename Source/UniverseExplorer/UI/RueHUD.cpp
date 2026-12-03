#include "UI/RueHUD.h"

#include "CanvasItem.h"
#include "Core/RueSettings.h"
#include "Core/RueUserSettings.h"
#include "Developer/RueDebugOverlay.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/UserInterfaceSettings.h"
#include "Exploration/RuePlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Rendering/RueGalaxyView.h"
#include "Rendering/RueSystemView.h"

namespace
{
	/**
	 * ART_DIRECTION.md palette, and its high-contrast set (M9 accessibility): white text and the brighter accents of the
	 * panels' high-contrast palette, the marker colours lightened towards white.
	 */
	struct FRueHudPalette
	{
		FLinearColor Text;
		FLinearColor SecondaryText;
		FLinearColor StellarBlue;
		FLinearColor WarmStar;
		FLinearColor AlertAmber;
		FLinearColor NebulaCyan;
		FLinearColor NebulaMagenta;
	};

	FRueHudPalette HudPalette(bool bHighContrast)
	{
		if (bHighContrast)
		{
			return { FLinearColor::White, FLinearColor(FColor(0xDD, 0xE3, 0xEA)), FLinearColor(FColor(0xA8, 0xCB, 0xFF)), FLinearColor(FColor(0xFF, 0xD4, 0xA6)),
				FLinearColor(FColor(0xFF, 0xD0, 0x5C)), FLinearColor(FColor(0x7F, 0xE6, 0xFF)), FLinearColor(FColor(0xEC, 0xA7, 0xDE)) };
		}
		return { FLinearColor(FColor(0xE8, 0xF0, 0xFA)), FLinearColor(FColor(0x9E, 0xAD, 0xC2)), FLinearColor(FColor(0x6E, 0xA8, 0xFF)), FLinearColor(FColor(0xFF, 0xB8, 0x6B)),
			FLinearColor(FColor(0xF2, 0xB8, 0x4B)), FLinearColor(FColor(0x4C, 0xC9, 0xF0)), FLinearColor(FColor(0xE0, 0x6C, 0xC8)) };
	}

	/** How the canvas draws this frame (F113): the user's text size and contrast, and the UI's DPI scale. */
	struct FRueHudStyle
	{
		FRueHudPalette Palette;
		/** Scale of the canvas text (Rue::Hud::CanvasTextScale). */
		float TextScale = 1.0f;
		/** Scale of markers, line widths and label offsets: the DPI scale, never below 1 (1 up to 1080p). */
		float PixelScale = 1.0f;
		/** High contrast: text gets a black shadow, so it reads over bright bodies and the Milky Way. */
		bool bShadow = false;
	};

	/** The style for a frame drawn on Target by the HUD of GameInstance's player. */
	FRueHudStyle HudStyleOf(const UGameInstance* GameInstance, const UCanvas* Target)
	{
		const FRueUserSettings& User = URueUserSettingsSubsystem::GetOrDefault(GameInstance);
		// The scale the game layer gives the Slate panels for this viewport (UUserInterfaceSettings' DPI curve).
		const float Dpi = Target ? GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(Target->SizeX, Target->SizeY)) : 1.0f;
		FRueHudStyle Style;
		Style.Palette = HudPalette(User.bHighContrast);
		Style.TextScale = Rue::Hud::CanvasTextScale(User.UiScale, Dpi);
		Style.PixelScale = Rue::Hud::CanvasTextScale(1.0f, Dpi);
		Style.bShadow = User.bHighContrast;
		return Style;
	}

	/** AHUD::DrawText in the frame's style: its text scale, and a shadow in high contrast. */
	void DrawHudText(UCanvas& Target, const FString& Text, const FLinearColor& Color, float X, float Y, UFont* Font, const FRueHudStyle& Style)
	{
		FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Text), Font ? Font : GEngine->GetMediumFont(), Color);
		Item.Scale = FVector2D(Style.TextScale, Style.TextScale);
		if (Style.bShadow)
		{
			Item.EnableShadow(FLinearColor::Black, FVector2D(Style.PixelScale, Style.PixelScale));
		}
		Target.DrawItem(Item);
	}
}

bool Rue::Hud::IsOccluded(const FVector& MarkerDirection, double MarkerDistanceM, const FVector& OccluderDirection, double OccluderAngularRadiusRad, double OccluderDistanceM)
{
	if (!(OccluderDistanceM < MarkerDistanceM * 0.999))
	{
		return false; // only nearer bodies occlude
	}
	const FVector A = MarkerDirection.GetSafeNormal();
	const FVector B = OccluderDirection.GetSafeNormal();
	if (A.IsZero() || B.IsZero())
	{
		return false;
	}
	return FMath::Acos(FMath::Clamp(A.Dot(B), -1.0, 1.0)) < OccluderAngularRadiusRad;
}

float Rue::Hud::CanvasTextScale(float UiScale, float DpiScale)
{
	const float Text = FMath::IsFinite(UiScale) && UiScale > 0.0f ? UiScale : 1.0f;
	const float Pixels = FMath::IsFinite(DpiScale) && DpiScale > 0.0f ? FMath::Max(1.0f, DpiScale) : 1.0f;
	return Text * Pixels;
}

void ARueHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas)
	{
		return;
	}
	DrawMarkers();
	// F113: while the Slate overlay is shown, the developer overlay (F3) is one of its panels, beside the OBJECTS panel (drawn
	// here it was hidden under that panel); the canvas draws it only without the overlay (UI hidden, H).
	const ARuePlayerController* Controller = Cast<ARuePlayerController>(GetOwningPlayerController());
	if ((Controller && Controller->IsDeveloperOverlayVisible() && !Controller->IsOverlayShown()) || (!Controller && GetDefault<URueSettings>()->bShowDebugOverlay))
	{
		DrawDeveloperOverlay();
	}
}

void ARueHUD::DrawMarkers()
{
	const ARuePlayerController* Controller = Cast<ARuePlayerController>(GetOwningPlayerController());
	const ARueSystemView* View = Controller ? Controller->GetSystemView() : nullptr;
	if (!View)
	{
		return;
	}
	const FRueObjectId Selected = Controller->GetSelectedId();
	UFont* Font = GEngine->GetSmallFont();
	// F113: labels follow the text size and contrast settings, and markers and labels the DPI scale, like the panels.
	const FRueHudStyle Style = HudStyleOf(GetGameInstance(), Canvas);
	const FRueHudPalette& Palette = Style.Palette;
	const double LabelGapX = 8.0 * Style.PixelScale;
	const double LabelGapY = 4.0 * Style.PixelScale;

	// Planets before moons so that, when labels collide, the parent keeps its label.
	TArray<const FRueBodyPlacement*> Ordered;
	for (const FRueBodyPlacement& Placement : View->GetPlacements())
	{
		Ordered.Add(&Placement);
	}
	Ordered.StableSort([&Selected](const FRueBodyPlacement& A, const FRueBodyPlacement& B)
	{
		const bool bASelected = A.Id == Selected, bBSelected = B.Id == Selected;
		return bASelected != bBSelected ? bASelected : A.Depth < B.Depth;
	});

	// Bodies drawn as meshes hide the markers of bodies behind them (tested in 3D, camera at the origin).
	const TArray<FRueBodyPlacement>& Occluders = View->GetPlacements();

	TArray<FBox2D> TakenLabels;
	for (const FRueBodyPlacement* Placement : Ordered)
	{
		const FVector Screen = Project(Placement->PositionUU, true);
		if (Screen.Z <= 0.0)
		{
			continue; // behind the camera
		}
		bool bOccluded = false;
		for (const FRueBodyPlacement& Occluder : Occluders)
		{
			bOccluded |= Occluder.bMeshVisible && Occluder.Id != Placement->Id && Rue::Hud::IsOccluded(Placement->PositionUU, Placement->DistanceM,
				Occluder.PositionUU, Occluder.AngularRadiusRad, Occluder.DistanceM);
		}
		if (bOccluded)
		{
			continue; // hidden behind a nearer body's disc
		}
		const bool bSelected = Placement->Id == Selected;
		const FLinearColor Color = bSelected ? Palette.AlertAmber : (Placement->bIsStar ? Palette.WarmStar : (Placement->Depth > 1 ? Palette.SecondaryText : Palette.StellarBlue));
		const float Size = (bSelected ? 9.0f : 4.0f) * Style.PixelScale;
		const float Thickness = 1.5f * Style.PixelScale;
		if (!Placement->bMeshVisible || bSelected)
		{
			// Diamond marker (colour is never the only indicator: the selection also gets a bracket and bold label).
			DrawLine(Screen.X - Size, Screen.Y, Screen.X, Screen.Y - Size, Color, Thickness);
			DrawLine(Screen.X, Screen.Y - Size, Screen.X + Size, Screen.Y, Color, Thickness);
			DrawLine(Screen.X + Size, Screen.Y, Screen.X, Screen.Y + Size, Color, Thickness);
			DrawLine(Screen.X, Screen.Y + Size, Screen.X - Size, Screen.Y, Color, Thickness);
		}
		if (!Controller->AreLabelsVisible() && !bSelected)
		{
			continue;
		}
		float TextWidth = 0.0f, TextHeight = 0.0f;
		const FString Label = bSelected ? FString::Printf(TEXT("[ %s ]"), *Placement->Name) : Placement->Name;
		GetTextSize(Label, TextWidth, TextHeight, Font, Style.TextScale);
		const FBox2D Box(FVector2D(Screen.X + LabelGapX, Screen.Y - TextHeight - LabelGapY), FVector2D(Screen.X + LabelGapX + TextWidth, Screen.Y - LabelGapY));
		bool bOverlaps = false;
		for (const FBox2D& Taken : TakenLabels)
		{
			bOverlaps |= Taken.Intersect(Box);
		}
		if (bOverlaps && !bSelected)
		{
			continue;
		}
		TakenLabels.Add(Box);
		DrawHudText(*Canvas, Label, Color, static_cast<float>(Box.Min.X), static_cast<float>(Box.Min.Y), Font, Style);
	}

	// Galaxy scale (M7): deep-sky objects (square marker) and galaxy stars (cross), after the system bodies so
	// their labels never displace a planet's.
	const ARueGalaxyView* Galaxy = Controller->GetGalaxyView();
	if (!Galaxy)
	{
		return;
	}
	for (const FRueGalaxyMarker& Marker : Galaxy->GetMarkers())
	{
		const FVector Screen = Project(Marker.PositionUU, true);
		if (Screen.Z <= 0.0 || Screen.X < 0.0 || Screen.Y < 0.0 || Screen.X > Canvas->ClipX || Screen.Y > Canvas->ClipY)
		{
			continue;
		}
		bool bOccluded = false;
		for (const FRueBodyPlacement& Occluder : Occluders)
		{
			bOccluded |= Occluder.bMeshVisible && Rue::Hud::IsOccluded(Marker.PositionUU, Marker.DistanceM, Occluder.PositionUU, Occluder.AngularRadiusRad, Occluder.DistanceM);
		}
		if (bOccluded)
		{
			continue;
		}
		const bool bSelected = Marker.Id == Selected;
		const FLinearColor Color = bSelected ? Palette.AlertAmber : (Marker.bDeepSky ? (Marker.ObjectType == ERueObjectType::Nebula ? Palette.NebulaMagenta
			: (Marker.ObjectType == ERueObjectType::Cluster ? Palette.WarmStar : Palette.NebulaCyan)) : Palette.SecondaryText);
		const float Size = (bSelected ? 8.0f : (Marker.bDeepSky ? 5.0f : 3.0f)) * Style.PixelScale;
		const float Thickness = Style.PixelScale;
		if (Marker.bDeepSky)
		{
			DrawLine(Screen.X - Size, Screen.Y - Size, Screen.X + Size, Screen.Y - Size, Color, Thickness);
			DrawLine(Screen.X + Size, Screen.Y - Size, Screen.X + Size, Screen.Y + Size, Color, Thickness);
			DrawLine(Screen.X + Size, Screen.Y + Size, Screen.X - Size, Screen.Y + Size, Color, Thickness);
			DrawLine(Screen.X - Size, Screen.Y + Size, Screen.X - Size, Screen.Y - Size, Color, Thickness);
		}
		else
		{
			DrawLine(Screen.X - Size, Screen.Y, Screen.X + Size, Screen.Y, Color, Thickness);
			DrawLine(Screen.X, Screen.Y - Size, Screen.X, Screen.Y + Size, Color, Thickness);
		}
		if (!Controller->AreLabelsVisible() && !bSelected)
		{
			continue;
		}
		float TextWidth = 0.0f, TextHeight = 0.0f;
		const FString Label = bSelected ? FString::Printf(TEXT("[ %s ]"), *Marker.Name) : Marker.Name;
		GetTextSize(Label, TextWidth, TextHeight, Font, Style.TextScale);
		const FBox2D Box(FVector2D(Screen.X + LabelGapX, Screen.Y - TextHeight - LabelGapY), FVector2D(Screen.X + LabelGapX + TextWidth, Screen.Y - LabelGapY));
		bool bOverlaps = false;
		for (const FBox2D& Taken : TakenLabels)
		{
			bOverlaps |= Taken.Intersect(Box);
		}
		if (bOverlaps && !bSelected)
		{
			continue;
		}
		TakenLabels.Add(Box);
		DrawHudText(*Canvas, Label, Color, static_cast<float>(Box.Min.X), static_cast<float>(Box.Min.Y), Font, Style);
	}
}

void ARueHUD::DrawDeveloperOverlay()
{
	// Only while the UI is hidden (DrawHUD): at the left edge from the middle of the view down, nothing covers it there.
	const FRueHudStyle Style = HudStyleOf(GetGameInstance(), Canvas);
	const TArray<FString> Lines = Rue::Debug::BuildOverlayLines(Rue::Debug::CaptureSnapshot(GetWorld()));
	const float Left = 16.0f * Style.PixelScale;
	const float Top = Canvas->ClipY * 0.5f;
	const float LineHeight = 18.0f * Style.TextScale;
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		DrawHudText(*Canvas, Lines[Index], Style.Palette.Text, Left, Top + LineHeight * static_cast<float>(Index), nullptr, Style);
	}
}
