// Video guide capture (M15): a scripted tour of the app, recorded frame by frame for the narrated video
// guide (Tools/Guide/README.md). Each segment of Tools/Guide/video_script.json is acted out for as long as
// its narration lasts (Saved/VideoGuide/timing.json, written by Tools/Guide/make_narration.ps1), and its
// frames are saved to Saved/VideoGuide/frames/<segment>/. Run rendered with a fixed time step so motion
// is smooth however slowly frames are saved, and off screen so that a minimised window or a locked session
// does not stop the frames being drawn:
//   Tools\test.ps1 -Gallery -Filter RUE.Runtime.VideoTour -ExtraArgs "-RueVideoTour -UseFixedTimeStep -FPS=20 -RenderOffScreen" -TimeoutSeconds 3600
// The test fails when a filmed segment is missing frames on disk or when the landing does not touch down.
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
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UnrealClient.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/SRueMainOverlay.h"

namespace
{
	/** The full moon of 2024-04-23 (TDB): the near side is lit from the Earth's direction, where the tour lands. */
	constexpr double TourStartS = 767188209.0;
	/** The landing time-lapse ends at the touchdown; without one after this much game time, the tour has failed. */
	constexpr int32 MaxLandingGameSeconds = 90;
	/** After the last segment: how long screenshot files still being written are waited for (real seconds). */
	constexpr double FrameWriteWaitS = 10.0;

	FRueObjectId TourId(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	/** Segments with frames of their own: "still", "motion" and "timelapse" (not "none", nor "reuse:<segment>"). */
	bool IsFilmed(const FString& Capture)
	{
		return Capture != TEXT("none") && !Capture.StartsWith(TEXT("reuse:"));
	}

	/** File name of a segment's frame (Tools/Guide/compose_video.py reads them in this order). */
	FString TourFrameName(int32 Frame)
	{
		return FString::Printf(TEXT("%05d.png"), Frame);
	}

	/**
	 * The frames 0 .. Requested - 1 that are not in SegmentFolder. A screenshot request is fulfilled by a later draw and
	 * a new request replaces one not yet fulfilled, so frames requested while nothing is drawn (a minimised window, a
	 * locked session) are lost and leave gaps in the numbering.
	 */
	TArray<FString> MissingTourFrames(const FString& SegmentFolder, int32 Requested)
	{
		TArray<FString> Missing;
		for (int32 Frame = 0; Frame < Requested; ++Frame)
		{
			const FString Name = TourFrameName(Frame);
			if (!FPaths::FileExists(FPaths::Combine(SegmentFolder, Name)))
			{
				Missing.Add(Name);
			}
		}
		return Missing;
	}

	/** Frames each filmed segment requested (segment id -> count), checked against the files once the tour is over. */
	using FTourFrameLedger = TMap<FString, int32>;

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
		FRueTourSegment(FAutomationTestBase* InTest, const TSharedRef<FTourFrameLedger>& InLedger, const FString& InId, const FString& InCapture,
			double InSeconds, int32 InFps, const FString& InFolder)
			: Test(InTest), Ledger(InLedger), Id(InId), Capture(InCapture), Seconds(InSeconds), Fps(InFps), Folder(InFolder)
		{
		}

		virtual bool Update() override
		{
			if (!IsFilmed(Capture))
			{
				return true;
			}
			const FTourContext C = FTourContext::Get();
			if (!C.IsValid())
			{
				Test->AddError(FString::Printf(TEXT("Video tour %s: the game world, controller, pawn or clock is gone; the segment was not filmed"), *Id));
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
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder, Id, TourFrameName(Requested)), /*bInShowUI*/ true, /*bAddFilenameSuffix*/ false);
				++Requested;
			}
			++Tick;
			if (bTimelapse)
			{
				// Until touchdown (at most MaxLandingGameSeconds of game time), then 1.5 s held at normal speed.
				const bool bLanded = C.Pawn->GetShipState().Phase == ERueShipPhase::Landed;
				if (!bHolding && (bLanded || Tick > MaxLandingGameSeconds * Fps))
				{
					CheckTouchdown(C, bLanded);
					bHolding = true;
					HoldLeft = Fps * 3 / 2;
				}
				if (bHolding && --HoldLeft <= 0)
				{
					bDraining = true;
				}
				return false;
			}
			if (Requested >= Target)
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

		/** The time-lapse shows a touchdown, and "You have landed!" follows: the ship must rest on the surface, landed gently. */
		void CheckTouchdown(const FTourContext& C, bool bLanded) const
		{
			const FRueShipState& Ship = C.Pawn->GetShipState();
			if (!bLanded)
			{
				Test->AddError(FString::Printf(TEXT("Video tour landing: no touchdown within %d s of game time (phase %d, %.0f m above the surface)"),
					MaxLandingGameSeconds, static_cast<int32>(Ship.Phase), C.Pawn->GetShipAltitudeM()));
				return;
			}
			const double MaxSpeedMPerS = FRueFlightTuning().MaxTouchdownSpeedMPerS;
			if (Ship.LastTouchdownSpeedMPerS > MaxSpeedMPerS)
			{
				Test->AddError(FString::Printf(TEXT("Video tour landing: touchdown at %.2f m/s, above the gentle limit of %.2f m/s"), Ship.LastTouchdownSpeedMPerS, MaxSpeedMPerS));
			}
			UE_LOG(LogTemp, Display, TEXT("RUE video tour: landing touched down after %.1f s of game time at %.2f m/s"),
				static_cast<double>(Tick) / Fps, Ship.LastTouchdownSpeedMPerS);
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
			else if (Id == TEXT("fly_saturn"))
			{
				// Enter in the search box (filmed in search_saturn): the box clears and the camera flies to the first result.
				if (const TSharedPtr<SRueMainOverlay> Overlay = C.Controller->GetOverlayWidget())
				{
					Overlay->SearchFor(FString());
				}
				if (FSlateApplication::IsInitialized())
				{
					FSlateApplication::Get().SetAllUserFocusToGameViewport();
				}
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
				// The time-lapse films the landing autopilot: the ship must be flying when J is pressed, and J must engage
				// it (above MaxLandingStartHeightM it answers "Too high to land" and the ship would only hover).
				const FRueShipState& Ship = C.Pawn->GetShipState();
				if (!C.Pawn->IsShipActive() || Ship.Phase != ERueShipPhase::Flying)
				{
					Test->AddError(FString::Printf(TEXT("Video tour landing: the ship is not flying when J is pressed (ship %s, phase %d)"),
						C.Pawn->IsShipActive() ? TEXT("active") : TEXT("not active"), static_cast<int32>(Ship.Phase)));
				}
				else
				{
					C.Controller->ToggleLanding();
					if (C.Pawn->GetShipState().Phase != ERueShipPhase::Landing)
					{
						Test->AddError(FString::Printf(TEXT("Video tour landing: J did not engage the landing autopilot %.0f km above the surface (phase %d)"),
							C.Pawn->GetShipAltitudeM() / 1000.0, static_cast<int32>(C.Pawn->GetShipState().Phase)));
					}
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
			if (Id == TEXT("time_fast"))
			{
				// The period key pressed four times, 0.4 s apart, so the rate is seen climbing: 10 s/s, 1 min/s, 10 min/s, 1 h/s.
				if (Frame % 8 == 0 && C.Clock->GetClock().GetRate() < 3600.0)
				{
					C.Controller->ApplyTimeControl(ERueTimeControl::Faster);
				}
			}
			else if (Id == TEXT("search_saturn"))
			{
				// Typed into the real search box, one letter at a time, so the real results list is filmed (audit F54).
				const int32 Letters = FMath::Clamp(FMath::FloorToInt32(T / 0.07), 0, 6);
				if (Letters != TypedLetters)
				{
					TypedLetters = Letters;
					if (const TSharedPtr<SRueMainOverlay> Overlay = C.Controller->GetOverlayWidget())
					{
						Overlay->SearchFor(FString(TEXT("Saturn")).Left(Letters));
					}
				}
			}
			else if (Id == TEXT("orbit_mars"))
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
			Ledger->Add(Id, Requested);
			UE_LOG(LogTemp, Display, TEXT("RUE video tour: %s done, %d frames requested"), *Id, Requested);
		}

		FAutomationTestBase* Test = nullptr;
		/** search_saturn: letters of "Saturn" typed so far (-1 before the first frame). */
		int32 TypedLetters = -1;
		TSharedRef<FTourFrameLedger> Ledger;
		FString Id;
		FString Capture;
		double Seconds = 0.0;
		int32 Fps = 20;
		FString Folder;
		bool bBegun = false;
		int32 Settle = 0;
		int32 Tick = 0;
		/** Screenshots requested so far; a request is only written by a later draw (see FRueTourFrameCheck). */
		int32 Requested = 0;
		bool bHolding = false;
		int32 HoldLeft = 0;
		bool bDraining = false;
	};

	/**
	 * After the last segment: every filmed segment requested frames, and every requested frame is on disk (the request
	 * counts say nothing about the files). Waits up to FrameWriteWaitS for screenshots still being written, then reports
	 * each segment with frames missing and deletes the tour's scratch settings file.
	 */
	class FRueTourFrameCheck : public IAutomationLatentCommand
	{
	public:
		FRueTourFrameCheck(FAutomationTestBase* InTest, const TSharedRef<FTourFrameLedger>& InLedger, const TArray<FString>& InFilmed, const FString& InFolder)
			: Test(InTest), Ledger(InLedger), Filmed(InFilmed), Folder(InFolder)
		{
		}

		virtual bool Update() override
		{
			const double NowS = FPlatformTime::Seconds();
			if (StartS < 0.0)
			{
				StartS = NowS;
			}
			if (NowS < NextCheckS)
			{
				return false;
			}
			NextCheckS = NowS + 0.5;
			if (CountMissing() > 0 && NowS - StartS < FrameWriteWaitS)
			{
				return false;
			}
			int32 RequestedTotal = 0;
			int32 MissingTotal = 0;
			for (const FString& Segment : Filmed)
			{
				const int32* Requested = Ledger->Find(Segment);
				if (!Requested || *Requested <= 0)
				{
					Test->AddError(FString::Printf(TEXT("Video tour %s: no frames were requested (the segment was not filmed)"), *Segment));
					continue;
				}
				RequestedTotal += *Requested;
				const TArray<FString> Missing = MissingTourFrames(FPaths::Combine(Folder, Segment), *Requested);
				MissingTotal += Missing.Num();
				if (!Missing.IsEmpty())
				{
					Test->AddError(FString::Printf(TEXT("Video tour %s: %d of %d requested frames were not written (first missing: %s). Film with -RenderOffScreen: a minimised window or a locked session draws nothing."),
						*Segment, Missing.Num(), *Requested, *Missing[0]));
				}
			}
			Test->AddInfo(FString::Printf(TEXT("Video tour: %d frames requested by %d filmed segments, %d missing on disk"), RequestedTotal, Filmed.Num(), MissingTotal));
			Rue::Tests::EndRuntimeScenario(TEXT("videotour"));
			return true;
		}

	private:
		int32 CountMissing() const
		{
			int32 Count = 0;
			for (const FString& Segment : Filmed)
			{
				const int32* Requested = Ledger->Find(Segment);
				Count += Requested ? MissingTourFrames(FPaths::Combine(Folder, Segment), *Requested).Num() : 0;
			}
			return Count;
		}

		FAutomationTestBase* Test = nullptr;
		TSharedRef<FTourFrameLedger> Ledger;
		TArray<FString> Filmed;
		FString Folder;
		double StartS = -1.0;
		double NextCheckS = 0.0;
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
	// The tour changes settings only in a scratch file, never the user's, and films the defaults (High quality, 100% text,
	// no high contrast) whatever the user chose. The frame check at the end deletes the scratch file.
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("videotour"))))
	{
		return false;
	}
	const FString Folder = FPaths::Combine(Root, TEXT("frames"));
	IFileManager::Get().DeleteDirectory(*Folder, false, true);
	IFileManager::Get().MakeDirectory(*Folder, true);
	const int32 Fps = static_cast<int32>(Timing->GetNumberField(TEXT("fps")));
	const TSharedRef<FTourFrameLedger> Ledger = MakeShared<FTourFrameLedger>();
	TArray<FString> Filmed;
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	for (const TSharedPtr<FJsonValue>& Value : Timing->GetArrayField(TEXT("segments")))
	{
		const TSharedPtr<FJsonObject> Segment = Value->AsObject();
		const FString SegmentId = Segment->GetStringField(TEXT("id"));
		const FString Capture = Segment->GetStringField(TEXT("capture"));
		if (IsFilmed(Capture))
		{
			Filmed.Add(SegmentId);
		}
		ADD_LATENT_AUTOMATION_COMMAND(FRueTourSegment(this, Ledger, SegmentId, Capture, Segment->GetNumberField(TEXT("seconds")), Fps, Folder));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FRueTourFrameCheck(this, Ledger, Filmed, Folder));
	return true;
}

// Audit F89/F124: the frame check finds the frames a lost screenshot request leaves out (no game session needed).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditVideoTourMissingFramesTest, "RUE.Audit.VideoTour.MissingFrames", RUE_UNIT_TEST_FLAGS)

bool FRueAuditVideoTourMissingFramesTest::RunTest(const FString& Parameters)
{
	// A segment whose third request was lost (00002.png never written), and a segment that wrote nothing.
	const FString Root = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("RueAuditVideoTour"));
	const FString Landing = FPaths::Combine(Root, TEXT("landing"));
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	bool bWritten = true;
	for (const int32 Frame : { 0, 1, 3 })
	{
		bWritten &= FFileHelper::SaveStringToFile(TEXT("png"), *FPaths::Combine(Landing, TourFrameName(Frame)));
	}
	if (TestTrue(TEXT("frame files written"), bWritten))
	{
		TestEqual(TEXT("frame file names as compose_video.py reads them"), TourFrameName(12), FString(TEXT("00012.png")));
		TestEqual(TEXT("no frame missing up to the gap"), MissingTourFrames(Landing, 2).Num(), 0);
		const TArray<FString> Gap = MissingTourFrames(Landing, 4);
		TestTrue(TEXT("the lost request leaves 00002.png missing"), Gap.Num() == 1 && Gap[0] == TEXT("00002.png"));
		TestEqual(TEXT("frames requested after the last one written are missing too"), MissingTourFrames(Landing, 6).Num(), 3);
		TestEqual(TEXT("a segment that wrote nothing misses every requested frame"), MissingTourFrames(FPaths::Combine(Root, TEXT("settings")), 1).Num(), 1);
	}
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	return true;
}

#endif
