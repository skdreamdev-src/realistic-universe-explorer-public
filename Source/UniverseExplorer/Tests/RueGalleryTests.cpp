// Visual-review gallery (M2/M4 visual review gate). Runs in a rendered game session only when
// -RueGalleryDir=<folder> is given (Tools/test.ps1 -Gallery); otherwise it is a no-op.
// Each stop snaps the camera deterministically, waits for the frame to settle, saves a screenshot and
// samples the frame rate of that framing (M4) into gallery_fps.csv next to the screenshots.

#include "Tests/RueTestHelpers.h"
#include "Simulation/RueEclipses.h"
#include "Core/RueUserSettings.h"
#include "HAL/FileManager.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueClockSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Save/RueExplorationState.h"
#include "Astronomy/RueRotation.h"
#include "Core/RueUniverseSubsystem.h"
#include "Catalog/RueReliefMaps.h"
#include "Exploration/RueFlightModel.h"
#include "Procedural/RueDeepSkyModels.h"
#include "Rendering/RueGalaxyView.h"
#include "Engine/GameInstance.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UnrealClient.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/SRueMainOverlay.h"

namespace
{
	/** The gallery's scratch settings file (Saved/rue_user_settings_gallery.json). */
	const TCHAR* GallerySettingsName = TEXT("gallery");

	UWorld* GalleryWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Game && Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	struct FGalleryStop
	{
		const TCHAR* BodyId;
		double DistanceM;
		/** Azimuth offset from the direction towards the Sun (rad): 0 = fully lit, pi = night side. */
		double SunRelativeAzimuthRad;
		double ElevationRad;
		const TCHAR* FileName;
		/** Simulation time of the shot (TDB s since J2000); NaN = scenario start. */
		double AtSecondsSinceJ2000 = std::numeric_limits<double>::quiet_NaN();
		/** Ship shots (M5): altitude above the mean surface (m); negative = orbit-camera shot. */
		double ShipAltitudeM = -1.0;
		bool bShipLanded = false;
		/** Nose-down pitch of the ship (rad). */
		double ShipPitchRad = 0.0;
		/** Procedural system seed (M6); negative = the solar system. BodyId may then be '@star' or '@ringed'. */
		int64 ProceduralSeed = -1;
		/** M7: how the camera direction is chosen for galaxy-scale shots (angles then offset the direction). */
		/** M8: Eclipse = the eclipse nearest AtSecondsSinceJ2000 (solar for "earth", lunar for "moon"), framed by GoToEclipse. */
		/** OverParent = the camera beyond the target on the line from its parent (the parent behind the target), angles offset it. */
		/** SettingsPanel = a Sun-relative shot with the settings panel open, high contrast and 125% text (M9 accessibility evidence). */
		/** VisitRedGiant (M11) = the nearest red giant the procedural galaxy draws becomes the active system. */
		/** LandedCrew (M14) = a landed ship stop, then a free camera at eye height near the astronaut and the rover. */
		/** SelectNearestStar (audit F106) = the FromSun framing of BodyId, then the main-sequence galaxy star nearest the Sun is selected but not visited (its inspector offers Visit system). */
		enum class EView : uint8 { SunRelative, GalacticPole, GalacticPlane, ObjectDisc, FromSun, VisitNearestStar, Eclipse, OverParent, SettingsPanel, VisitRedGiant, LandedCrew, SelectNearestStar };
		EView View = EView::SunRelative;
		/** Benchmark (M7): the same framing with the galaxy layers hidden, to measure their frame cost. */
		bool bGalaxyOff = false;
		/** M9 benchmark: quality preset for the shot (-1 = High, the default). */
		int8 Quality = -1;
		/** M9: the shot in realistic brightness (no display gains for galaxy light and nebulae). */
		bool bRealisticBrightness = false;
		/** Audit (F68, F106-F113): text size of the shot; 0 = the rule above (1.0, or 1.25 for SettingsPanel). */
		float UiScale = 0.0f;
		/** Audit: overlay panels shown, bits: 1 the EVENTS tab, 2 the search "S" typed, 4 the developer overlay (F3), 8 the settings panel scrolled to its end. */
		uint8 OverlayPanels = 0;
	};

	/** Camera direction (unit, the active system's ecliptic axes) from the target towards the camera for M7 shots. */
	FVector3d GalleryDirection(const FGalleryStop& Stop, URueUniverseSubsystem* Universe, const FRueObjectId& Id)
	{
		const FRueGalacticFrame& Frame = Universe->GetGalacticFrame();
		const Rue::Galactic::FRueRotation3& EclipticToGc = Frame.GetEclipticToGalactocentric();
		FVector3d Direction(1.0, 0.0, 0.0);
		switch (Stop.View)
		{
		case FGalleryStop::EView::GalacticPole:
			// Tilt from the north pole by the stop's elevation offset, towards the Sun's side.
			Direction = EclipticToGc.ApplyInverse(FVector3d(-FMath::Sin(Stop.ElevationRad), 0.0, FMath::Cos(Stop.ElevationRad)));
			break;
		case FGalleryStop::EView::GalacticPlane:
			Direction = EclipticToGc.ApplyInverse(FVector3d(FMath::Cos(Stop.SunRelativeAzimuthRad), FMath::Sin(Stop.SunRelativeAzimuthRad), FMath::Sin(Stop.ElevationRad)).GetSafeNormal());
			break;
		case FGalleryStop::EView::ObjectDisc:
			if (const FRueCelestialBodyRecord* Record = Universe->GetGalaxyCatalog().FindById(Id))
			{
				const Rue::Galactic::FRueRotation3 Axes = Rue::DeepSky::ObjectAxesInIcrs(*Record, Rue::DeepSky::SeedFor(Id, Universe->GetGalaxyModel()->GetProfile().Seed));
				// Between the disc normal and the major axis: a three-quarter view of the disc.
				const FVector3d Icrs = (Axes.Rows[2] * FMath::Cos(Stop.ElevationRad) + Axes.Rows[0] * FMath::Sin(Stop.ElevationRad)).GetSafeNormal();
				Direction = Rue::Rotation::IcrfToEclipticJ2000().RotateVector(Icrs);
			}
			break;
		case FGalleryStop::EView::FromSun:
		default:
		{
			FVector3d Position;
			double Radius = 0.0;
			if (Universe->LocateGalaxyObject(Id, Position, Radius))
			{
				Direction = (-Position).GetSafeNormal(); // the side facing the Sun: the view from home
			}
			break;
		}
		}
		return Direction.GetSafeNormal();
	}

	/** 2017-05-24 00:00 TDB, Saturn's northern summer solstice: rings open about 26.7 degrees to the Sun. */
	constexpr double SaturnSolstice2017S = 548856000.0;
	constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FRueGallerySnap, FGalleryStop, Stop, double, ScenarioStartS);
bool FRueGallerySnap::Update()
{
	UWorld* World = GalleryWorld();
	ARuePlayerController* Controller = World ? Cast<ARuePlayerController>(World->GetFirstPlayerController()) : nullptr;
	ARueExplorerPawn* Pawn = Controller ? Controller->GetExplorerPawn() : nullptr;
	URueSimulationSubsystem* Simulation = World ? World->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
	if (!Pawn || !Simulation || !Clock)
	{
		return true;
	}
	if (IConsoleVariable* GalaxyEnable = IConsoleManager::Get().FindConsoleVariable(TEXT("rue.Galaxy.Enable")))
	{
		GalaxyEnable->Set(Stop.bGalaxyOff ? 0 : 1, ECVF_SetByCode);
	}
	// M9: quality preset through the user settings (RunTest switched them to the gallery's scratch file before any stop,
	// on every path, -RueProfileGpu included).
	if (URueUserSettingsSubsystem* UserSettings = World->GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>())
	{
		FRueUserSettings Settings = UserSettings->Get();
		Settings.Quality = Stop.Quality >= 0 ? static_cast<ERueQualityLevel>(Stop.Quality) : ERueQualityLevel::High;
		Settings.bEnhancedVisibility = !Stop.bRealisticBrightness;
		const bool bPanel = Stop.View == FGalleryStop::EView::SettingsPanel;
		Settings.UiScale = Stop.UiScale > 0.0f ? Stop.UiScale : (bPanel ? 1.25f : 1.0f);
		Settings.bHighContrast = bPanel;
		UserSettings->Set(Settings);
		Controller->ApplyUserSettings();
		if (Controller->IsSettingsPanelVisible() != bPanel)
		{
			Controller->ToggleSettingsPanel();
		}
		// Every stop starts from a clean overlay (OBJECTS, no search, every list at its top); audit stops open what they show.
		if (const TSharedPtr<SRueMainOverlay> Overlay = Controller->GetOverlayWidget())
		{
			FRueOverlayUiState Ui;
			Ui.TextScale = Overlay->GetUiState().TextScale;
			Ui.LeftTab = (Stop.OverlayPanels & 1) != 0 ? 3 : 0;
			Ui.SettingsScrollOffset = (Stop.OverlayPanels & 8) != 0 ? 1.0e5f : 0.0f;
			Overlay->RestoreUiState(Ui);
			if ((Stop.OverlayPanels & 2) != 0)
			{
				Overlay->SearchFor(TEXT("S"));
			}
			else if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().SetAllUserFocusToGameViewport();
			}
		}
		if (Controller->IsDeveloperOverlayVisible() != ((Stop.OverlayPanels & 4) != 0))
		{
			Controller->ToggleDeveloperOverlay();
		}
	}
	const double ShotTimeS = FMath::IsNaN(Stop.AtSecondsSinceJ2000) ? ScenarioStartS : Stop.AtSecondsSinceJ2000;
	Clock->ApplyControl(TEXT("GalleryTime"), [ShotTimeS](FRueSimulationClock& C) { return C.SetSecondsSinceJ2000(ShotTimeS); });
	// System for this shot: the solar system, or a procedural one by seed (M6).
	URueUniverseSubsystem* Universe = World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>();
	const TOptional<uint64>& ActiveSeed = Universe->GetActiveProceduralSeed();
	if (Stop.View == FGalleryStop::EView::Eclipse)
	{
		if (ActiveSeed.IsSet())
		{
			Controller->ReturnToSol();
		}
		const bool bSolar = FString(Stop.BodyId) == TEXT("earth");
		const double Day = 86400.0;
		const TArray<FRueEclipse> Found = Simulation->GetEclipseSource().Find(ShotTimeS - 20.0 * Day, ShotTimeS + 20.0 * Day);
		const FRueEclipse* Best = nullptr;
		for (const FRueEclipse& Eclipse : Found)
		{
			if ((Eclipse.Kind == ERueEclipseKind::Solar) == bSolar
				&& (!Best || FMath::Abs(Eclipse.GreatestSecondsSinceJ2000 - ShotTimeS) < FMath::Abs(Best->GreatestSecondsSinceJ2000 - ShotTimeS)))
			{
				Best = &Eclipse;
			}
		}
		if (Best)
		{
			Controller->GoToEclipse(*Best);
		}
		return true;
	}
	if (Stop.View == FGalleryStop::EView::VisitNearestStar)
	{
		// M7: the main-sequence galaxy star nearest the Sun becomes the active system (same star every run).
		TArray<FRueGalaxyStar> Near;
		Universe->GetGalaxyModel()->StarsNear(Universe->GetGalacticFrame().GetSunPositionPc(), 8.0, Near);
		Near.RemoveAll([](const FRueGalaxyStar& Star) { return Star.Star.IsEvolved(); });
		if (!Near.IsEmpty())
		{
			Controller->VisitGalaxyStar(Near[0].Id, false);
		}
	}
	else if (Stop.View == FGalleryStop::EView::VisitRedGiant)
	{
		// M11: the nearest red giant drawn by the procedural galaxy (nearer ones are Hipparcos stars).
		const FRueGalaxyModel& Model = *Universe->GetGalaxyModel();
		FRueGalaxyStar Giant;
		double Best = TNumericLimits<double>::Max();
		TArray<FIntVector> Cells;
		TArray<FRueGalaxyStar> Stars;
		for (int32 Band = 0; Band < Model.GetBands().Num(); ++Band)
		{
			if (Model.GetBands()[Band].Population != ERueGalaxyPopulation::Giant)
			{
				continue;
			}
			Model.CellsAround(Band, Model.GetSunPositionPc(), Cells);
			for (const FIntVector& Cell : Cells)
			{
				Model.GenerateCell(FRueGalaxyCellKey{ Band, Cell }, Stars);
				for (const FRueGalaxyStar& Star : Stars)
				{
					const double Distance = (Star.PositionPc - Model.GetSunPositionPc()).Size();
					if (Distance < Best && !Model.IsReplacedByRealSky(Star))
					{
						Best = Distance;
						Giant = Star;
					}
				}
			}
		}
		if (Best < TNumericLimits<double>::Max())
		{
			Controller->VisitGalaxyStar(Giant.Id, false);
		}
	}
	else if (Stop.ProceduralSeed >= 0 && (!ActiveSeed.IsSet() || *ActiveSeed != static_cast<uint64>(Stop.ProceduralSeed)))
	{
		Controller->GenerateSystem(static_cast<uint64>(Stop.ProceduralSeed));
	}
	else if (Stop.ProceduralSeed < 0 && ActiveSeed.IsSet())
	{
		Controller->ReturnToSol();
	}
	if (Stop.View != FGalleryStop::EView::SunRelative && Stop.View != FGalleryStop::EView::VisitNearestStar && Stop.View != FGalleryStop::EView::SettingsPanel
		&& Stop.View != FGalleryStop::EView::OverParent && Stop.View != FGalleryStop::EView::VisitRedGiant && Stop.View != FGalleryStop::EView::LandedCrew)
	{
		FRueObjectId Target;
		FRueObjectId::TryParse(Stop.BodyId, Target);
		const FVector3d Direction = GalleryDirection(Stop, Universe, Target);
		Pawn->SnapToFocus(Target, Stop.DistanceM, FMath::Atan2(Direction.Y, Direction.X), FMath::Asin(FMath::Clamp(Direction.Z, -1.0, 1.0)));
		FRueObjectId Selected = Target;
		if (Stop.View == FGalleryStop::EView::SelectNearestStar)
		{
			// The main-sequence galaxy star nearest the Sun (the one VisitNearestStar visits), selected but not visited.
			TArray<FRueGalaxyStar> Near;
			Universe->GetGalaxyModel()->StarsNear(Universe->GetGalacticFrame().GetSunPositionPc(), 8.0, Near);
			Near.RemoveAll([](const FRueGalaxyStar& Candidate) { return Candidate.Star.IsEvolved(); });
			if (!Near.IsEmpty())
			{
				Selected = Near[0].Id;
			}
		}
		Controller->SelectObject(Selected);
		return true;
	}
	FRueObjectId Id;
	if (FString(Stop.BodyId).StartsWith(TEXT("@")))
	{
		const bool bRinged = FString(Stop.BodyId) == TEXT("@ringed");
		for (const FRueCelestialBodyRecord* Record : Universe->GetCatalog().GetAllObjects())
		{
			if ((bRinged && Record->Rings.IsSet()) || (!bRinged && Record->ObjectType == ERueObjectType::Star))
			{
				Id = Record->Id;
				break;
			}
		}
	}
	else
	{
		FRueObjectId::TryParse(Stop.BodyId, Id);
	}
	const FRueBodyState* State = Simulation->FindState(Id);
	const FVector3d ToSun = State && State->PositionM.SizeSquared() > 0.0 ? -State->PositionM : FVector3d(1.0, 0.0, 0.0);
	if (Stop.View == FGalleryStop::EView::OverParent && State && State->PositionRelativeToParentM.SizeSquared() > 0.0)
	{
		const FVector3d Out = State->PositionRelativeToParentM.GetSafeNormal();
		Pawn->SnapToFocus(Id, Stop.DistanceM, FMath::Atan2(Out.Y, Out.X) + Stop.SunRelativeAzimuthRad, FMath::Asin(FMath::Clamp(Out.Z, -1.0, 1.0)) + Stop.ElevationRad);
		Controller->SelectObject(Id);
		return true;
	}
	if (Stop.ShipAltitudeM >= 0.0 && State)
	{
		// Ship above the point at the given azimuth from the sub-solar direction; nose pointing east-ish.
		const double Azimuth = FMath::Atan2(ToSun.Y, ToSun.X) + Stop.SunRelativeAzimuthRad;
		const FVector3d Up(FMath::Cos(Stop.ElevationRad) * FMath::Cos(Azimuth), FMath::Cos(Stop.ElevationRad) * FMath::Sin(Azimuth), FMath::Sin(Stop.ElevationRad));
		const FVector3d Forward = Up.Cross(FVector3d(0.0, 0.0, 1.0)).GetSafeNormal();
		const FQuat4d Orientation = FRotationMatrix::MakeFromXZ(FVector(Forward), FVector(Up)).ToQuat() * FQuat4d(FVector3d(0.0, 1.0, 0.0), Stop.ShipPitchRad);
		const int32 Index = Simulation->GetEphemeris().FindIndex(Id);
		const double Radius = Simulation->GetEphemeris().GetRecord(Index).MeanRadiusM.Get(1.0e6);
		FRueSavedView View;
		View.Mode = ERueSavedViewMode::Ship;
		View.AnchorId = Id;
		View.OffsetFromAnchorM = Up * (Radius + (Stop.bShipLanded ? FRueFlightTuning().ClearanceM : Stop.ShipAltitudeM));
		View.ShipOrientation = Orientation;
		if (Stop.bShipLanded)
		{
			const FQuat4d ToBodyFixed = State->BodyToEcliptic.Inverse();
			View.ShipPhase = ERueSavedShipPhase::Landed;
			View.ShipLandedBodyFixedM = ToBodyFixed.RotateVector(View.OffsetFromAnchorM);
			View.ShipLandedBodyFixedOrientation = ToBodyFixed * Orientation;
		}
		Pawn->ApplyView(View);
		UE_LOG(LogTemp, Display, TEXT("RUE gallery: %s ship stop (landed %d, view %d)"), Stop.FileName, Stop.bShipLanded ? 1 : 0, static_cast<int32>(Stop.View));
		if (Stop.View == FGalleryStop::EView::LandedCrew && Stop.bShipLanded)
		{
			// Eye height (1.8 m) about 19 m from the astronaut, looking back at it, the rover and the parked ship.
			// Camera and target sit on the terrain (the relief surface the ship landed on), not on the mean sphere.
			const FVector3d Level = (Forward - Up * Forward.Dot(Up)).GetSafeNormal();
			const FVector3d Right = Level.Cross(Up);
			FRueFlightBody Body;
			Body.RadiusM = Radius;
			Body.BodyToEcliptic = State->BodyToEcliptic;
			const FRueReliefMap* Relief = Universe ? Universe->FindReliefMap(Id) : nullptr;
			Body.Relief = Relief && Relief->HasHeights() ? Relief : nullptr;
			auto OnGround = [&](const FVector3d& Horizontal, double Height)
			{
				const FVector3d Direction = (Up * Radius + Horizontal).GetSafeNormal();
				return Direction * (Rue::Flight::SurfaceRadiusM(Body, Direction) + Height);
			};
			const FVector3d CameraOffset = OnGround(Level * 22.0 + Right * 20.0, 1.8);
			const FVector3d Target = OnGround(Level * 6.0 + Right * 6.0, 1.0);
			FRueSavedView Free;
			Free.Mode = ERueSavedViewMode::Free;
			Free.AnchorId = Id;
			Free.OffsetFromAnchorM = CameraOffset;
			Free.LookDirection = (Target - CameraOffset).GetSafeNormal();
			const bool bApplied = Pawn->ApplyView(Free);
			UE_LOG(LogTemp, Display, TEXT("RUE gallery: landed-crew free camera %s (mode %d)"), bApplied ? TEXT("applied") : TEXT("rejected"), static_cast<int32>(Pawn->GetCameraMode()));
		}
	}
	else
	{
		double Distance = Stop.DistanceM;
		if (Distance <= 0.0 && FString(Stop.BodyId) == TEXT("@star"))
		{
			// System overview: 2.5 x the outermost body's distance from the star.
			for (const FRueBodyState& Body : Simulation->GetStates())
			{
				Distance = FMath::Max(Distance, 2.5 * Body.PositionM.Size());
			}
		}
		Pawn->SnapToFocus(Id, Distance, FMath::Atan2(ToSun.Y, ToSun.X) + Stop.SunRelativeAzimuthRad, Stop.ElevationRad);
	}
	Controller->SelectObject(Id);
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FRueGalleryShot, FString, Path);
bool FRueGalleryShot::Update()
{
	FScreenshotRequest::RequestScreenshot(Path, /*bInShowUI*/ true, /*bAddFilenameSuffix*/ false);
	UE_LOG(LogTemp, Display, TEXT("RUE gallery: %s"), *Path);
	return true;
}

/** Measures frames over a wall-clock window (starting next frame) and appends "label,avg_fps,worst_ms,frames" to a CSV. */
class FRueGalleryFpsSample : public IAutomationLatentCommand
{
public:
	FRueGalleryFpsSample(FString InCsvPath, FString InLabel, double InWindowSeconds)
		: CsvPath(MoveTemp(InCsvPath)), Label(MoveTemp(InLabel)), WindowSeconds(InWindowSeconds)
	{
	}

	virtual bool Update() override
	{
		const double NowS = FPlatformTime::Seconds();
		if (StartS < 0.0)
		{
			StartS = NowS;
			return false;
		}
		++Frames;
		WorstFrameS = FMath::Max(WorstFrameS, FApp::GetDeltaTime());
		const double ElapsedS = NowS - StartS;
		if (ElapsedS < WindowSeconds)
		{
			return false;
		}
		const double AverageFps = Frames / ElapsedS;
		int32 GalaxyInstances = 0;
		if (UWorld* World = GalleryWorld())
		{
			const ARuePlayerController* Controller = Cast<ARuePlayerController>(World->GetFirstPlayerController());
			const ARueGalaxyView* Galaxy = Controller ? Controller->GetGalaxyView() : nullptr;
			GalaxyInstances = Galaxy ? Galaxy->GetStats().DrawnInstances : 0;
		}
		UE_LOG(LogTemp, Display, TEXT("RUE gallery fps: %s avg %.1f fps, worst frame %.1f ms over %d frames, %d galaxy instances"), *Label, AverageFps, WorstFrameS * 1000.0, Frames, GalaxyInstances);
		FFileHelper::SaveStringToFile(FString::Printf(TEXT("%s,%.1f,%.1f,%d,%d\n"), *Label, AverageFps, WorstFrameS * 1000.0, Frames, GalaxyInstances),
			*CsvPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
		return true;
	}

private:
	FString CsvPath;
	FString Label;
	double WindowSeconds = 2.0;
	double StartS = -1.0;
	double WorstFrameS = 0.0;
	int32 Frames = 0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueGalleryTest, "RUE.Runtime.Gallery", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueGalleryTest::RunTest(const FString& Parameters)
{
	FString Folder;
	if (!FParse::Value(FCommandLine::Get(), TEXT("RueGalleryDir="), Folder) || Folder.IsEmpty())
	{
		AddInfo(TEXT("No -RueGalleryDir given; gallery skipped."));
		return true;
	}
	UWorld* World = GalleryWorld();
	if (!TestNotNull(TEXT("game world"), World))
	{
		return false;
	}
	// Every stop sets the quality, brightness, text size and contrast through the user settings: they go to a scratch
	// file, never the user's, on every path below (the -RueProfileGpu benchmark too). The last command deletes it.
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(GallerySettingsName)))
	{
		return false;
	}
	// Freeze time so every shot is reproducible at the scenario date.
	URueClockSubsystem* Clock = World->GetSubsystem<URueClockSubsystem>();
	Clock->ApplyControl(TEXT("GalleryPause"), [](FRueSimulationClock& C) { C.Pause(); return ERueClockResult::Ok; });
	const double ScenarioStartS = Clock->GetClock().GetSecondsSinceJ2000();

	const FGalleryStop Stops[] = {
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("01_earth.png") },
		{ TEXT("moon"), 7.0e6, 0.9, 0.2, TEXT("02_moon.png") },
		{ TEXT("sol"), 6.0e9, 2.5, 0.15, TEXT("03_sun.png") },
		{ TEXT("jupiter"), 3.0e8, 0.5, 0.15, TEXT("04_jupiter.png") },
		{ TEXT("saturn"), 4.0e8, 0.7, 0.45, TEXT("05_saturn.png") },
		{ TEXT("mars"), 1.6e7, 0.5, 0.2, TEXT("06_mars.png") },
		{ TEXT("sol"), 6.0e11, 0.0, 1.2, TEXT("07_inner_system.png") },
		{ TEXT("sol"), 9.0e12, 0.0, 0.9, TEXT("08_outer_system.png") },
		// M4 presentation: atmosphere limb and cloud layer on a crescent; planet shadow across the rings.
		{ TEXT("earth"), 2.0e7, 2.5, 0.1, TEXT("09_earth_crescent.png") },
		{ TEXT("saturn"), 5.0e8, 0.9, 0.35, TEXT("10_saturn_ring_shadow_2017.png"), SaturnSolstice2017S },
		// Close approach: silhouettes, LOD0 mesh and shells at large pixel radii.
		{ TEXT("earth"), 9.0e6, 0.8, 0.15, TEXT("11_earth_close.png") },
		{ TEXT("moon"), 3.0e6, 1.2, 0.1, TEXT("12_moon_close.png") },
		// M5 spacecraft (chase camera, lit by the true Sun direction): low Earth orbit, landed on the Moon.
		{ TEXT("earth"), 0.0, 1.0, 0.3, TEXT("13_ship_earth_orbit.png"), std::numeric_limits<double>::quiet_NaN(), 400000.0, false, 0.35 },
		{ TEXT("moon"), 0.0, 1.15, 0.1, TEXT("14_ship_moon_landed.png"), std::numeric_limits<double>::quiet_NaN(), 0.0, true, 0.0 },
		// M6 procedural system (seed 1011 has a ringed giant): overview and the ringed planet. Always labelled procedural.
		{ TEXT("@star"), 0.0, 0.6, 0.55, TEXT("15_procedural_system.png"), std::numeric_limits<double>::quiet_NaN(), -1.0, false, 0.0, 1011 },
		{ TEXT("@ringed"), 0.0, 0.8, 0.35, TEXT("16_procedural_ringed_planet.png"), std::numeric_limits<double>::quiet_NaN(), -1.0, false, 0.0, 1011 },
		// Back to the solar system (the next runtime tests expect it).
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("17_back_to_sol.png") },
		// M7 galaxy scale (scale-transition review and benchmark). Distances in m; 1 pc = 3.0857e16 m.
		{ TEXT("milky-way"), 8178.05 * 3.0857e16, 0.0, 0.0, TEXT("18_milky_way_from_the_sun.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun },
		{ TEXT("sol"), 30.0 * 3.0857e16, 0.0, 0.0, TEXT("19_solar_neighbourhood_30pc.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun },
		{ TEXT("milky-way"), 45000.0 * 3.0857e16, 0.0, 0.0, TEXT("20_galaxy_face_on.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::GalacticPole },
		{ TEXT("milky-way"), 40000.0 * 3.0857e16, 2.0, 0.08, TEXT("21_galaxy_edge_on.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::GalacticPlane },
		{ TEXT("m31"), 70000.0 * 3.0857e16, 0.0, 0.6, TEXT("22_andromeda.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::ObjectDisc },
		{ TEXT("m42"), 18.0 * 3.0857e16, 0.0, 0.0, TEXT("23_orion_nebula.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun },
		{ TEXT("m57"), 0.5 * 3.0857e16, 0.0, 0.0, TEXT("24_ring_nebula.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun },
		{ TEXT("m45"), 8.0 * 3.0857e16, 0.0, 0.0, TEXT("25_pleiades.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun },
		{ TEXT("m104"), 60000.0 * 3.0857e16, 0.0, 0.0, TEXT("26_sombrero.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun },
		// Local Group: beyond the Milky Way on the line from Andromeda through the Sun, looking at Andromeda past the Milky Way.
		{ TEXT("m31"), 2.3e6 * 3.0857e16, 0.0, 0.0, TEXT("27_local_group.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun },
		{ TEXT("@star"), 0.0, 0.6, 0.55, TEXT("28_galaxy_star_system.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::VisitNearestStar },
		// Back to the solar system.
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("29_back_to_sol.png") },
		// Benchmark: framings 01, 07 and 20 with the galaxy layers hidden (their cost = the FPS difference).
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("30_earth_galaxy_off.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SunRelative, true },
		{ TEXT("sol"), 6.0e11, 0.0, 1.2, TEXT("31_inner_system_galaxy_off.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SunRelative, true },
		{ TEXT("milky-way"), 45000.0 * 3.0857e16, 0.0, 0.0, TEXT("32_galaxy_face_on_galaxy_off.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::GalacticPole, true },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("33_back_to_sol.png") },
		// M8: eclipses (the Moon's shadow on Earth, Earth's shadow on the Moon), the fictional station and the real sky.
		{ TEXT("earth"), 0.0, 0.0, 0.0, TEXT("34_annular_solar_eclipse_2027-02-06.png"), 855201600.0, -1.0, false, 0.0, -1, FGalleryStop::EView::Eclipse },
		{ TEXT("earth"), 0.0, 0.0, 0.0, TEXT("35_total_solar_eclipse_2027-08-02.png"), 870473220.0, -1.0, false, 0.0, -1, FGalleryStop::EView::Eclipse },
		{ TEXT("moon"), 0.0, 0.0, 0.0, TEXT("36_total_lunar_eclipse_2028-12-31.png"), 915166320.0, -1.0, false, 0.0, -1, FGalleryStop::EView::Eclipse },
		// Half an orbit after the scenario start the station is in sunlight (at the start it is in Earth's umbra).
		{ TEXT("fictional.tessera-station"), 160.0, 0.7, 0.35, TEXT("37_tessera_station.png"), 849268800.0 + 2900.0 },
		{ TEXT("fictional.tessera-station"), 260.0, 0.35, 0.25, TEXT("38_station_over_earth.png"), 849268800.0 + 2900.0, -1.0, false, 0.0, -1, FGalleryStop::EView::OverParent },
		// Orion as seen from the Solar System: the camera ~70 au from the Sun on the line to Alnitak (Hipparcos layer).
		{ TEXT("hip.26727"), 250.62474554108695 * 3.0856775814913673e16 - 1.0e13, 0.0, 0.0, TEXT("39_orion_real_sky.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("40_back_to_sol.png") },
		// M9: quality presets (A/B/C framings for the benchmark).
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("41_quality_low_earth.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SunRelative, false, 0 },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("42_quality_medium_earth.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SunRelative, false, 1 },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("43_quality_high_earth.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SunRelative, false, 2 },
		{ TEXT("milky-way"), 8178.05 * 3.0857e16, 0.0, 0.0, TEXT("44_quality_low_milky_way.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun, false, 0 },
		{ TEXT("milky-way"), 8178.05 * 3.0857e16, 0.0, 0.0, TEXT("45_quality_medium_milky_way.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun, false, 1 },
		{ TEXT("milky-way"), 8178.05 * 3.0857e16, 0.0, 0.0, TEXT("46_quality_high_milky_way.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::FromSun, false, 2 },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("47_back_to_sol.png") },
		// M9: accessibility (settings panel, high contrast, 125% text) and the boards' display mode (realistic brightness).
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("48_settings_panel_high_contrast.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SettingsPanel },
		{ TEXT("m31"), 70000.0 * 3.0857e16, 0.0, 0.6, TEXT("49_andromeda_realistic_brightness.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::ObjectDisc, false, -1, true },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("50_back_to_sol.png") },
		// M10: the central line of the 2024-04-08 total eclipse drawn on Earth (NASA: greatest at 25N 104W, 268 s, 198 km).
		{ TEXT("earth"), 0.0, 0.0, 0.0, TEXT("51_eclipse_path_2024-04-08.png"), 765872309.0, -1.0, false, 0.0, -1, FGalleryStop::EView::Eclipse },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("52_back_to_sol.png") },
		// M11: a red giant's system (planets laid out around its progenitor, the inner ones engulfed).
		{ TEXT("@star"), 0.0, 0.6, 0.55, TEXT("53_red_giant_system.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::VisitRedGiant },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("54_back_to_sol.png") },
		// M12: mapped imagery. The Moon's near side from the Earth side at the full moon of 2024-04-23 (23:49 UTC),
		// and Mercury (MESSENGER). 01, 02, 04, 06, 11 and 51 also show the maps (51: the eclipse path over North America).
		{ TEXT("moon"), 1.2e7, UE_DOUBLE_PI, 0.0, TEXT("55_moon_near_side_full_moon.png"), 767188209.0, -1.0, false, 0.0, -1, FGalleryStop::EView::OverParent },
		{ TEXT("mercury"), 1.0e7, 0.6, 0.2, TEXT("56_mercury.png") },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("57_back_to_sol.png") },
		// M13: terrain relief (LOLA, MOLA, MESSENGER slope maps; the near-surface patch follows the elevation grid).
		// The Moon at first quarter (2024-04-15 19:13 UTC) from the Earth side: the terminator crosses the near side.
		{ TEXT("moon"), 7.0e6, UE_DOUBLE_PI, 0.0, TEXT("58_moon_first_quarter_relief.png"), 766480449.0, -1.0, false, 0.0, -1, FGalleryStop::EView::OverParent },
		// A low pass 15 km over the Moon with the Sun 7 deg above the horizon (azimuth 83 deg from the sub-solar point).
		{ TEXT("moon"), 0.0, 1.45, 0.25, TEXT("59_moon_low_sun_flight.png"), 766480449.0, 15000.0, false, 0.35 },
		{ TEXT("mars"), 1.1e7, 1.2, 0.3, TEXT("60_mars_terminator_relief.png") },
		{ TEXT("mercury"), 7.0e6, 1.25, 0.25, TEXT("61_mercury_terminator_relief.png") },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("62_back_to_sol.png") },
		// M14: production models (ship v003, station v002) with baked PBR materials; 13, 14, 37 and 38 show them too.
		{ TEXT("fictional.tessera-station"), 75.0, 0.9, 0.3, TEXT("63_tessera_station_close.png"), 849268800.0 + 2900.0 },
		{ TEXT("earth"), 0.0, 0.3, 0.2, TEXT("64_ship_sunlit.png"), std::numeric_limits<double>::quiet_NaN(), 400000.0, false, 0.15 },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("65_back_to_sol.png") },
		// M14: landed, with the astronaut and the rover beside the ship (low Sun on the Moon, afternoon on Mars).
		{ TEXT("moon"), 0.0, 1.25, 0.15, TEXT("66_landed_crew_moon.png"), std::numeric_limits<double>::quiet_NaN(), 0.0, true, 0.0 },
		{ TEXT("mars"), 0.0, 0.9, 0.3, TEXT("67_landed_crew_mars.png"), std::numeric_limits<double>::quiet_NaN(), 0.0, true, 0.0, -1, FGalleryStop::EView::LandedCrew },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("68_back_to_sol.png") },
		// Audit (F68, F106-F113): the overlay at 75 % and 200 % text; each stop sets its own text size and overlay panels.
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("69_layout_200_settings_end.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SettingsPanel, false, -1, false, 2.0f, 8 },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("70_layout_200_events_search_f3.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SunRelative, false, -1, false, 2.0f, 1 | 2 | 4 },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("71_layout_075_events.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SunRelative, false, -1, false, 0.75f, 1 },
		{ TEXT("sol"), 30.0 * 3.0857e16, 0.0, 0.0, TEXT("72_layout_200_galaxy_star.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SelectNearestStar, false, -1, false, 2.0f },
		// F107 at the sizes where the detail line used to run into Go (125 % and up): EVENTS alone.
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("73_layout_150_events.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SunRelative, false, -1, false, 1.5f, 1 },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("74_layout_200_events.png"), NaN, -1.0, false, 0.0, -1, FGalleryStop::EView::SunRelative, false, -1, false, 2.0f, 1 },
		{ TEXT("earth"), 2.2e7, 0.6, 0.25, TEXT("75_back_to_sol.png") },
	};
	// -RueProfileGpu: frame Earth with the galaxy layers on, then log one ProfileGPU breakdown (M7 benchmark).
	if (FParse::Param(FCommandLine::Get(), TEXT("RueProfileGpu")))
	{
		ADD_LATENT_AUTOMATION_COMMAND(FRueGallerySnap(Stops[0], ScenarioStartS));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(2.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FExecStringLatentCommand(TEXT("ProfileGPU")));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(2.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]() { Rue::Tests::EndRuntimeScenario(GallerySettingsName); return true; }));
		return true;
	}
	const FString CsvPath = FPaths::Combine(Folder, TEXT("gallery_fps.csv"));
	FFileHelper::SaveStringToFile(TEXT("shot,avg_fps,worst_frame_ms,frames,galaxy_instances_drawn\n"), *CsvPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	// -RueGalleryOnly=<a>+<b>: only the stops whose file name contains one of the +-separated substrings (development aid).
	FString OnlyList;
	TArray<FString> Only;
	if (FParse::Value(FCommandLine::Get(), TEXT("RueGalleryOnly="), OnlyList))
	{
		OnlyList.ParseIntoArray(Only, TEXT("+"));
	}
	for (const FGalleryStop& Stop : Stops)
	{
		if (!Only.IsEmpty() && !Only.ContainsByPredicate([&Stop](const FString& Part) { return FString(Stop.FileName).Contains(Part); }))
		{
			continue;
		}
		ADD_LATENT_AUTOMATION_COMMAND(FRueGallerySnap(Stop, ScenarioStartS));
		// Quality shots: let the star bands rebuild. EVENTS shots: the eclipse search runs about 3 ms per frame (audit F103).
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(Stop.Quality >= 0 ? 4.0f : ((Stop.OverlayPanels & 1) != 0 ? 6.0f : 1.0f)));
		// Freshly generated materials compile on first use; never capture placeholder shading.
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.5f));
		ADD_LATENT_AUTOMATION_COMMAND(FRueGalleryShot(FPaths::Combine(Folder, Stop.FileName)));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.5f));
		ADD_LATENT_AUTOMATION_COMMAND(FRueGalleryFpsSample(CsvPath, FPaths::GetBaseFilename(Stop.FileName), 2.0));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]() { Rue::Tests::EndRuntimeScenario(GallerySettingsName); return true; }));
	return true;
}

#endif
