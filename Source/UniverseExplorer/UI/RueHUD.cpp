#include "UI/RueHUD.h"

#include "Core/RueSettings.h"
#include "Developer/RueDebugOverlay.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Exploration/RuePlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Rendering/RueGalaxyView.h"
#include "Rendering/RueSystemView.h"

namespace
{
	// ART_DIRECTION.md palette.
	const FLinearColor TextColor = FLinearColor(FColor(0xE8, 0xF0, 0xFA));
	const FLinearColor SecondaryText = FLinearColor(FColor(0x9E, 0xAD, 0xC2));
	const FLinearColor StellarBlue = FLinearColor(FColor(0x6E, 0xA8, 0xFF));
	const FLinearColor WarmStar = FLinearColor(FColor(0xFF, 0xB8, 0x6B));
	const FLinearColor AlertAmber = FLinearColor(FColor(0xF2, 0xB8, 0x4B));
	const FLinearColor NebulaCyan = FLinearColor(FColor(0x4C, 0xC9, 0xF0));
	const FLinearColor NebulaMagenta = FLinearColor(FColor(0xE0, 0x6C, 0xC8));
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

void ARueHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas)
	{
		return;
	}
	DrawMarkers();
	const ARuePlayerController* Controller = Cast<ARuePlayerController>(GetOwningPlayerController());
	if ((Controller && Controller->IsDeveloperOverlayVisible()) || (!Controller && GetDefault<URueSettings>()->bShowDebugOverlay))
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
		const FLinearColor Color = bSelected ? AlertAmber : (Placement->bIsStar ? WarmStar : (Placement->Depth > 1 ? SecondaryText : StellarBlue));
		const float Size = bSelected ? 9.0f : 4.0f;
		if (!Placement->bMeshVisible || bSelected)
		{
			// Diamond marker (colour is never the only indicator: the selection also gets a bracket and bold label).
			DrawLine(Screen.X - Size, Screen.Y, Screen.X, Screen.Y - Size, Color, 1.5f);
			DrawLine(Screen.X, Screen.Y - Size, Screen.X + Size, Screen.Y, Color, 1.5f);
			DrawLine(Screen.X + Size, Screen.Y, Screen.X, Screen.Y + Size, Color, 1.5f);
			DrawLine(Screen.X, Screen.Y + Size, Screen.X - Size, Screen.Y, Color, 1.5f);
		}
		if (!Controller->AreLabelsVisible() && !bSelected)
		{
			continue;
		}
		float TextWidth = 0.0f, TextHeight = 0.0f;
		const FString Label = bSelected ? FString::Printf(TEXT("[ %s ]"), *Placement->Name) : Placement->Name;
		GetTextSize(Label, TextWidth, TextHeight, Font, 1.0f);
		const FBox2D Box(FVector2D(Screen.X + 8.0, Screen.Y - TextHeight - 4.0), FVector2D(Screen.X + 8.0 + TextWidth, Screen.Y - 4.0));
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
		DrawText(Label, Color, Box.Min.X, Box.Min.Y, Font, 1.0f);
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
		const FLinearColor Color = bSelected ? AlertAmber : (Marker.bDeepSky ? (Marker.ObjectType == ERueObjectType::Nebula ? NebulaMagenta
			: (Marker.ObjectType == ERueObjectType::Cluster ? WarmStar : NebulaCyan)) : SecondaryText);
		const float Size = bSelected ? 8.0f : (Marker.bDeepSky ? 5.0f : 3.0f);
		if (Marker.bDeepSky)
		{
			DrawLine(Screen.X - Size, Screen.Y - Size, Screen.X + Size, Screen.Y - Size, Color, 1.0f);
			DrawLine(Screen.X + Size, Screen.Y - Size, Screen.X + Size, Screen.Y + Size, Color, 1.0f);
			DrawLine(Screen.X + Size, Screen.Y + Size, Screen.X - Size, Screen.Y + Size, Color, 1.0f);
			DrawLine(Screen.X - Size, Screen.Y + Size, Screen.X - Size, Screen.Y - Size, Color, 1.0f);
		}
		else
		{
			DrawLine(Screen.X - Size, Screen.Y, Screen.X + Size, Screen.Y, Color, 1.0f);
			DrawLine(Screen.X, Screen.Y - Size, Screen.X, Screen.Y + Size, Color, 1.0f);
		}
		if (!Controller->AreLabelsVisible() && !bSelected)
		{
			continue;
		}
		float TextWidth = 0.0f, TextHeight = 0.0f;
		const FString Label = bSelected ? FString::Printf(TEXT("[ %s ]"), *Marker.Name) : Marker.Name;
		GetTextSize(Label, TextWidth, TextHeight, Font, 1.0f);
		const FBox2D Box(FVector2D(Screen.X + 8.0, Screen.Y - TextHeight - 4.0), FVector2D(Screen.X + 8.0 + TextWidth, Screen.Y - 4.0));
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
		DrawText(Label, Color, Box.Min.X, Box.Min.Y, Font, 1.0f);
	}
}

void ARueHUD::DrawDeveloperOverlay()
{
	const TArray<FString> Lines = Rue::Debug::BuildOverlayLines(Rue::Debug::CaptureSnapshot(GetWorld()));
	constexpr float Left = 16.0f;
	const float Top = Canvas->ClipY * 0.5f;
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		DrawText(Lines[Index], TextColor, Left, Top + 18.0f * static_cast<float>(Index));
	}
}
