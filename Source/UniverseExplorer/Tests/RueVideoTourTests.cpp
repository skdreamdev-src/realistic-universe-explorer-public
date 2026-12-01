// Video guide capture (M15): a scripted tour of the app, recorded frame by frame for the narrated video
// guide (Tools/Guide/README.md). Each segment of Tools/Guide/video_script.json is acted out for as long as
// its narration lasts (Saved/VideoGuide/timing.json, written by Tools/Guide/make_narration.ps1), and its
// frames are saved to Saved/VideoGuide/frames/<segment>/. Run rendered with a fixed time step so motion
// is smooth however slowly frames are saved:
//   Tools\test.ps1 -Gallery -Filter RUE.Runtime.VideoTour -ExtraArgs "-RueVideoTour -UseFixedTimeStep -FPS=20" -TimeoutSeconds 3600
// Without -RueVideoTour the test does nothing (it is not part of the regular runtime suite's work).

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueClockSubsystem.h"
#include "Core/RueUserSettings.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RueFlightModel.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

namespace
{
	/** The full moon of 2024-04-23 (TDB): the near side is lit from the Earth's direction, where the tour lands. */
	constexpr double TourStartS = 767188209.0;

	FRueObjectId TourId(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	struct FTourContext
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		URueClockSubsystem* Clock = nullptr;

		static FTourContext Get()
		{
			FTourContext C;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == EWorldType::Game && Context.World())
				{
					C.World = Context.World();
				}
			}
			C.Controller = C.World ? Cast<ARuePlayerController>(C.World->GetFirstPlayerController()) : nullptr;
			C.Pawn = C.Controller ? C.Controller->GetExplorerPawn() : nullptr;
			C.Clock = C.World ? C.World->GetSubsystem<URueClockSubsystem>() : nullptr;
			return C;
		}

		bool IsValid() const { return Controller && Pawn && Clock; }
	};

	/** One segment: begin actions, settle frames (not saved), captured frames with per-frame actions, end actions. */
	class FRueTourSegment : public IAutomationLatentCommand
	{
	public:
		FRueTourSegment(const FString& InId, const FString& InCapture, double InSeconds, int32 InFps, const FString& InFolder)
			: Id(InId), Capture(InCapture), Seconds(InSeconds), Fps(InFps), Folder(InFolder)
		{
		}

		virtual bool Update() override
		{
			const FTourContext C = FTourContext::Get();
			if (!C.IsValid() || Capture == TEXT("none") || Capture.StartsWith(TEXT("reuse:")))
			{
				return true;
			}
			if (!bBegun)
			{
				bBegun = true;
				Begin(C);
				UE_LOG(LogTemp, Display, TEXT("RUE video tour: %s (%s, %.1f s)"), *Id, *Capture, Seconds);
				return false;
			}
			if (Settle > 0)
			{
				--Settle;
				return false;
			}
			if (Id == TEXT("free_walk") && (Tick == 0 || Tick % 50 == 49))
			{
				LogShipView(C, *FString::Printf(TEXT("frame %d"), Tick));
			}
			if (bDraining)
			{
				// A screenshot request is fulfilled by the next frame's draw: wait one frame before the next segment
				// changes the scene, or the last frame of this segment would show the next one.
				End(C);
				return true;
			}
			const bool bStill = Capture == TEXT("still");
			const bool bTimelapse = Capture == TEXT("timelapse");
			const int32 Target = bStill ? 1 : FMath::CeilToInt32(Seconds * Fps) + 10;
			PerFrame(C, Tick);
			const bool bSave = !bTimelapse || bHolding || Tick % 4 == 0;
			if (bSave)
			{
				const FString Path = FPaths::Combine(Folder, Id, FString::Printf(TEXT("%05d.png"), Saved));
				FScreenshotRequest::RequestScreenshot(Path, /*bInShowUI*/ true, /*bAddFilenameSuffix*/ false);
				++Saved;
			}
			++Tick;
			if (bTimelapse)
			{
				// Until touchdown (at most 90 s of game time), then 1.5 s held at normal speed.
				if (!bHolding && (C.Pawn->GetShipState().Phase == ERueShipPhase::Landed || Tick > 90 * Fps))
				{
					bHolding = true;
					HoldLeft = Fps * 3 / 2;
				}
				if (bHolding && --HoldLeft <= 0)
				{
					bDraining = true;
				}
				return false;
			}
			if (Saved >= Target)
			{
				bDraining = true;
			}
			return false;
		}

	private:
		/** Logs where the camera is relative to the ship (diagnostics of the walk-around chapter). */
		static void LogShipView(const FTourContext& C, const TCHAR* Label)
		{
			FVector3d ShipM = C.Pawn->GetShipPositionM();
			FQuat4d Orientation;
			const bool bParked = C.Pawn->GetParkedShip(ShipM, Orientation);
			UE_LOG(LogTemp, Display, TEXT("RUE video tour walk %s: t=%.3f mode=%d parked=%d altitude=%.1f m, %.2f m from the ship"),
				Label, C.Clock->GetClock().GetSecondsSinceJ2000(), static_cast<int32>(C.Pawn->GetCameraMode()), bParked ? 1 : 0,
				C.Pawn->GetAltitudeAboveFocusM(), (ShipM - C.Pawn->GetCameraPositionM()).Size());
		}

		void Begin(const FTourContext& C)
		{
			Settle = Capture == TEXT("still") ? 12 : 2;
			if (Id == TEXT("start"))
			{
				C.Clock->ApplyControl(TEXT("VideoTourStart"), [](FRueSimulationClock& Clock) { Clock.Resume(); Clock.SetRate(1.0); return Clock.SetSecondsSinceJ2000(TourStartS); });
				C.Controller->ReturnToSol();
				C.Controller->SelectObject(TourId(TEXT("earth")));
				Settle = 40;
			}
			else if (Id == TEXT("select_mars"))
			{
				C.Controller->SelectObject(TourId(TEXT("mars")));
			}
			else if (Id == TEXT("fly_mars"))
			{
				C.Controller->FocusOn(TourId(TEXT("mars")));
			}
			else if (Id == TEXT("time_fast"))
			{
				for (int32 Step = 0; Step < 30 && C.Clock->GetClock().GetRate() < 3600.0; ++Step)
				{
					C.Controller->ApplyTimeControl(ERueTimeControl::Faster);
				}
			}
			else if (Id == TEXT("fly_saturn"))
			{
				C.Controller->SelectObject(TourId(TEXT("saturn")));
				C.Controller->FocusOn(TourId(TEXT("saturn")));
			}
			else if (Id == TEXT("system_map"))
			{
				C.Controller->ToggleMapView();
			}
			else if (Id == TEXT("moon_go"))
			{
				C.Controller->SelectObject(TourId(TEXT("moon")));
				C.Controller->FocusOn(TourId(TEXT("moon")));
			}
			else if (Id == TEXT("ship_enter"))
			{
				C.Controller->ToggleShip();
			}
			else if (Id == TEXT("landing"))
			{
				if (C.Pawn->GetShipState().Phase == ERueShipPhase::Flying)
				{
					C.Controller->ToggleLanding();
				}
			}
			else if (Id == TEXT("landed_crew"))
			{
				Settle = 30;
			}
			else if (Id == TEXT("free_walk"))
			{
				LogShipView(C, TEXT("before V"));
				C.Controller->ToggleShip(); // V again: step out, the free camera stays where the chase camera was
				LogShipView(C, TEXT("after V"));
			}
			else if (Id == TEXT("save"))
			{
				C.Controller->AddBookmark(TEXT("Moon landing site"));
			}
			else if (Id == TEXT("galaxy_map"))
			{
				C.Controller->ToggleGalaxyMap();
				Settle = 16; // let new shaders and star bands settle (no placeholder materials on screen)
			}
			else if (Id == TEXT("back_home"))
			{
				if (C.Controller->IsGalaxyMap())
				{
					C.Controller->ToggleGalaxyMap();
				}
				C.Controller->ReturnToSol();
				Settle = 16;
			}
			else if (Id == TEXT("settings"))
			{
				C.Controller->ToggleSettingsPanel();
			}
		}

		void PerFrame(const FTourContext& C, int32 Frame)
		{
			const int32 Total = FMath::Max(FMath::CeilToInt32(Seconds * Fps), 1);
			const double T = static_cast<double>(Frame) / Total;
			if (Id == TEXT("orbit_mars"))
			{
				if (T < 0.55)
				{
					C.Pawn->AddLookInput(FVector2D(6.0, 0.0)); // right-drag: orbit
				}
				else if (T < 0.85)
				{
					C.Pawn->AddZoomInput(0.06f); // wheel: zoom in
				}
			}
			else if (Id == TEXT("ship_enter") && T < 0.8 && C.Pawn->GetShipAltitudeM() > 120000.0)
			{
				// W towards the Moon until about 120 km up, then hover: J then starts a real autopilot landing
				// (flying straight down would end in a gentle 2 m/s touchdown of its own).
				C.Pawn->AddMoveInput(FVector(1.0, 0.0, 0.0));
			}
			else if (Id == TEXT("free_walk"))
			{
				if (T > 0.1 && T < 0.25)
				{
					C.Pawn->AddLookInput(FVector2D(1.5, 0.0)); // look about 15 degrees right, towards the astronaut and the rover
				}
				if (T > 0.35 && T < 0.48)
				{
					// Walk towards them at about 3 m/s and stop with the ship, the astronaut and the rover in view (further on,
					// the walk passes them); the view looks 8 degrees down, so a little up input keeps the walk level.
					C.Pawn->AddMoveInput(FVector(0.45, 0.0, 0.07));
				}
			}
		}

		void End(const FTourContext& C)
		{
			if (Id == TEXT("time_fast"))
			{
				C.Controller->ApplyTimeControl(ERueTimeControl::RealTime);
			}
			else if (Id == TEXT("system_map"))
			{
				C.Controller->ToggleMapView();
			}
			else if (Id == TEXT("settings"))
			{
				C.Controller->ToggleSettingsPanel();
			}
			UE_LOG(LogTemp, Display, TEXT("RUE video tour: %s done, %d frames saved"), *Id, Saved);
		}

		FString Id;
		FString Capture;
		double Seconds = 0.0;
		int32 Fps = 20;
		FString Folder;
		bool bBegun = false;
		int32 Settle = 0;
		int32 Tick = 0;
		int32 Saved = 0;
		bool bHolding = false;
		int32 HoldLeft = 0;
		bool bDraining = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueVideoTourTest, "RUE.Runtime.VideoTour", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueVideoTourTest::RunTest(const FString& Parameters)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("RueVideoTour")))
	{
		AddInfo(TEXT("No -RueVideoTour given; video tour skipped."));
		return true;
	}
	const FTourContext C = FTourContext::Get();
	if (!TestTrue(TEXT("game world, controller, pawn, clock"), C.IsValid()))
	{
		return false;
	}
	const FString Root = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("VideoGuide"));
	FString Text;
	TSharedPtr<FJsonObject> Timing;
	if (!TestTrue(TEXT("Saved/VideoGuide/timing.json (run Tools/Guide/make_narration.ps1)"), FFileHelper::LoadFileToString(Text, *FPaths::Combine(Root, TEXT("timing.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Timing) && Timing.IsValid()))
	{
		return false;
	}
	const FString Folder = FPaths::Combine(Root, TEXT("frames"));
	IFileManager::Get().DeleteDirectory(*Folder, false, true);
	IFileManager::Get().MakeDirectory(*Folder, true);
	// The tour changes settings only in a scratch file, never the user's.
	if (URueUserSettingsSubsystem* UserSettings = C.World->GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>())
	{
		const FString Scratch = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("rue_user_settings_videotour.json"));
		IFileManager::Get().Delete(*Scratch, false, true, true);
		UserSettings->SetFilePathForTesting(Scratch);
	}
	const int32 Fps = static_cast<int32>(Timing->GetNumberField(TEXT("fps")));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	for (const TSharedPtr<FJsonValue>& Value : Timing->GetArrayField(TEXT("segments")))
	{
		const TSharedPtr<FJsonObject> Segment = Value->AsObject();
		ADD_LATENT_AUTOMATION_COMMAND(FRueTourSegment(Segment->GetStringField(TEXT("id")), Segment->GetStringField(TEXT("capture")),
			Segment->GetNumberField(TEXT("seconds")), Fps, Folder));
	}
	return true;
}

#endif
