#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueCelestialBody.h"
#include "Astronomy/RueOrbit.h"
#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalogParser.h"
#include "Catalog/RueReliefMaps.h"
#include "Catalog/RueStarCatalog.h"
#include "Core/RueClockSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "Misc/Paths.h"
#include "Rendering/RueGalaxyView.h"
#include "Rendering/RueScaledSpace.h"
#include "Rendering/RueSpacecraftView.h"
#include "Rendering/RueSystemView.h"
#include "Save/RueExplorationState.h"
#include "Simulation/RueEphemeris.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UI/RueHUD.h"

// Audit fixes of the rendering layer (F1, F28, F29, F30, F55): the pure rules behind the system, spacecraft and galaxy
// views, without a world (RUE.Audit.*), and the same rules wired into the views of a game session (F28, F30, F31, F55,
// F97: RUE.Runtime.RenderingAuditScenario, Tools/test.ps1 -Runtime).

using Rue::Tests::NearlyEqualRelative;
using Rue::Tests::ValueMessage;

namespace
{
	constexpr double EarthGM = 3.986004418e14; // m^3/s^2
	constexpr double MoonGM = 4.9028e12;
	constexpr double SunGM = 1.32712440041279419e20;
	constexpr double SaturnSystemGM = 3.7940585e16;
	/** 2026-11-30 00:00 TDB, the scenario start (s since J2000). */
	constexpr double ScenarioStartS = 849268800.0;
	constexpr double SolarRadiusM = 6.957e8;
	/** ARueSystemView::PatchMaxAltitudeM. */
	constexpr double PatchMaxAltitudeM = 200000.0;
	/** The catalogue star nearest the Solar System (Rigil Kentaurus, pc). */
	constexpr double NearestCatalogStarFromSunPc = 1.348;

	FRueOrbitalElements MakeElements(double A, double E, double I, double Node, double ArgP, double M0, double EpochS)
	{
		FRueOrbitalElements Elements;
		Elements.Model = TEXT("keplerian");
		Elements.ReferenceFrame = TEXT("ecliptic-j2000");
		Elements.EpochSecondsSinceJ2000 = EpochS;
		Elements.SemiMajorAxisM = A;
		Elements.Eccentricity = E;
		Elements.InclinationRad = I;
		Elements.LongitudeOfAscendingNodeRad = Node;
		Elements.ArgumentOfPeriapsisRad = ArgP;
		Elements.MeanAnomalyAtEpochRad = M0;
		return Elements;
	}

	/** Angle between two vectors (rad); pi when either is zero (a direction that vanished). */
	double AngleRad(const FVector3d& A, const FVector3d& B)
	{
		return A.IsZero() || B.IsZero() ? UE_DOUBLE_PI : FMath::Atan2(A.Cross(B).Size(), A.Dot(B));
	}

	/** Unit direction of a latitude and longitude (deg) in a body's axes (+Z north). */
	FVector3d DirectionAt(double LatitudeDeg, double LongitudeDeg)
	{
		const double Latitude = FMath::DegreesToRadians(LatitudeDeg);
		const double Longitude = FMath::DegreesToRadians(LongitudeDeg);
		return FVector3d(FMath::Cos(Latitude) * FMath::Cos(Longitude), FMath::Cos(Latitude) * FMath::Sin(Longitude), FMath::Sin(Latitude));
	}

	/**
	 * A state another model (the Moon table, the N-body integrator) gives a body whose catalog orbit puts it at Kepler:
	 * turned along the orbit, moved out and off the orbit plane, the velocity turned with it and scaled. (At 2026-11-30
	 * the table Moon is 13,600 km from the Kepler Moon, mostly along its orbit.)
	 */
	FRueBodyState OverriddenState(const FRueStateVector& Kepler, ERueStateSource Source, double AlongTrackDeg, double RadialFactor, double OffPlaneM, double SpeedFactor)
	{
		const FVector3d Normal = Kepler.PositionM.Cross(Kepler.VelocityMPerS).GetSafeNormal();
		const FQuat4d AlongTrack(Normal, FMath::DegreesToRadians(AlongTrackDeg));
		FRueBodyState State;
		State.bHasOrbit = true;
		State.bOrbitEvaluated = true;
		State.StateSource = Source;
		State.PositionRelativeToParentM = AlongTrack.RotateVector(Kepler.PositionM) * RadialFactor + Normal * OffPlaneM;
		State.VelocityRelativeToParentMPerS = AlongTrack.RotateVector(Kepler.VelocityMPerS) * SpeedFactor;
		return State;
	}

	/** What M_RueGalaxyPoints adds, in float: the float anchor-to-camera vector and the float offset of the star from the anchor (pc). */
	FVector3d GpuSpriteVectorPc(const FVector3d& AnchorPc, const FVector3d& CameraPc, const FVector3d& StarPc)
	{
		const FVector3f Anchor(AnchorPc - CameraPc);
		const FVector3f Offset(StarPc - AnchorPc);
		return FVector3d(Anchor + Offset);
	}

	/** A solid body as ARueSystemView draws it: mean radius, the semi-axes of its drawn ellipsoid and its deepest terrain (m). */
	struct FDrawnGlobe
	{
		FString Id;
		double MeanM = 0.0;
		FVector3d RadiiM = FVector3d::ZeroVector;
		double LowestTerrainM = 0.0;
	};

	/**
	 * The solid bodies of the shipped solar system (solar_system.json) with the view's radii: the catalog's mean radius and
	 * triaxial radii (the mean sphere without them), and the deepest terrain of their elevation grids (relief_maps.json).
	 */
	bool LoadDrawnGlobes(FAutomationTestBase& Test, TArray<FDrawnGlobe>& OutGlobes)
	{
		const FRueCatalogParseResult Solar = Rue::Catalog::LoadDatasetFile(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Catalogs/solar_system.json")));
		TArray<FRueReliefMap> Maps;
		TArray<FString> Errors;
		const bool bRelief = Rue::Relief::LoadFile(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Imagery/relief_maps.json")), FPaths::ProjectDir(), Maps, Errors);
		if (!Test.TestTrue(TEXT("solar_system.json loads"), Solar.Dataset.IsSet())
			|| !Test.TestTrue(TEXT("relief_maps.json and its grids load: ") + FString::Join(Errors, TEXT("; ")), bRelief))
		{
			return false;
		}
		for (const FRueCelestialBodyRecord& Record : Solar.Dataset->Objects)
		{
			if (Record.ObjectType == ERueObjectType::Star || Record.ObjectType == ERueObjectType::Spacecraft)
			{
				continue; // no near-surface patch
			}
			FDrawnGlobe& Globe = OutGlobes.AddDefaulted_GetRef();
			Globe.Id = Record.Id.ToString();
			Globe.MeanM = Record.MeanRadiusM.Get(Record.Radii.IsSet() ? Record.Radii->EquatorialAM : 1.0e6);
			Globe.RadiiM = Record.Radii.IsSet() ? FVector3d(Record.Radii->EquatorialAM, Record.Radii->EquatorialBM, Record.Radii->PolarM) : FVector3d(Globe.MeanM);
			const FRueReliefMap* Relief = Maps.FindByPredicate([&Record](const FRueReliefMap& Map) { return Map.BodyId == Record.Id; });
			Globe.LowestTerrainM = Relief && Relief->HasHeights() ? static_cast<double>(Relief->MinHeightM) : 0.0;
		}
		return Test.TestTrue(FString::Printf(TEXT("the planets and the Moon are drawn globes (%d)"), OutGlobes.Num()), OutGlobes.Num() >= 9);
	}

	const FDrawnGlobe* FindGlobe(const TArray<FDrawnGlobe>& Globes, const TCHAR* Id)
	{
		return Globes.FindByPredicate([Id](const FDrawnGlobe& Globe) { return Globe.Id == Id; });
	}
}

BEGIN_DEFINE_SPEC(FRueAuditRenderingOrbitLineSpec, "RUE.Audit.Rendering.OrbitLines", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditRenderingOrbitLineSpec)

void FRueAuditRenderingOrbitLineSpec::Define()
{
	It(TEXT("recovers osculating elements that propagate back to the state, also in the reference plane and on a circle"), [this]()
	{
		struct FCase { const TCHAR* Name; double A, E, I, Node, ArgP, M0; };
		const FCase Cases[] = {
			{ TEXT("Moon-like"), 3.844e8, 0.0549, FMath::DegreesToRadians(5.145), 2.1, 0.7, 1.3 },
			{ TEXT("Earth-like, i = 2.7e-7 rad"), 1.496e11, 0.0167, 2.7e-7, 3.0, 1.8, -2.0 },
			{ TEXT("in the reference plane"), 1.496e11, 0.0167, 0.0, 0.0, 1.8, -2.0 },
			{ TEXT("circular"), 1.0e9, 0.0, 0.3, 1.0, 0.0, 0.5 },
			{ TEXT("eccentric"), 1.0e9, 0.9, 1.0, 4.0, 5.0, 3.0 },
			{ TEXT("retrograde in the reference plane"), 1.0e9, 0.3, UE_DOUBLE_PI, 0.0, 1.0, 2.0 },
		};
		const double Mu = EarthGM + MoonGM;
		for (const FCase& Case : Cases)
		{
			FRueStateVector State;
			if (!TestTrue(FString::Printf(TEXT("%s: propagated"), Case.Name),
				Rue::Orbit::Propagate(MakeElements(Case.A, Case.E, Case.I, Case.Node, Case.ArgP, Case.M0, ScenarioStartS), Mu, ScenarioStartS, State) == ERueOrbitStatus::Ok))
			{
				continue;
			}
			FRueOrbitalElements Osculating;
			if (!TestTrue(FString::Printf(TEXT("%s: osculating elements"), Case.Name),
				Rue::SystemView::OsculatingElementsFromState(State.PositionM, State.VelocityMPerS, Mu, ScenarioStartS, Osculating)))
			{
				continue;
			}
			FRueStateVector Back;
			TestTrue(FString::Printf(TEXT("%s: they propagate"), Case.Name), Rue::Orbit::Propagate(Osculating, Mu, ScenarioStartS, Back) == ERueOrbitStatus::Ok);
			const double PositionError = (Back.PositionM - State.PositionM).Size() / State.PositionM.Size();
			const double VelocityError = (Back.VelocityMPerS - State.VelocityMPerS).Size() / State.VelocityMPerS.Size();
			TestTrue(ValueMessage(*FString::Printf(TEXT("%s: position round trip (relative)"), Case.Name), PositionError, 0.0), PositionError < 1.0e-9);
			TestTrue(ValueMessage(*FString::Printf(TEXT("%s: velocity round trip (relative)"), Case.Name), VelocityError, 0.0), VelocityError < 1.0e-9);
			TestTrue(ValueMessage(*FString::Printf(TEXT("%s: semi-major axis"), Case.Name), Osculating.SemiMajorAxisM, Case.A),
				NearlyEqualRelative(Osculating.SemiMajorAxisM, Case.A, 1.0e-9));
			TestTrue(ValueMessage(*FString::Printf(TEXT("%s: eccentricity"), Case.Name), Osculating.Eccentricity, Case.E), FMath::Abs(Osculating.Eccentricity - Case.E) < 1.0e-9);
		}
	});

	It(TEXT("refuses states without a closed orbit"), [this]()
	{
		const double Mu = EarthGM + MoonGM;
		FRueOrbitalElements Elements;
		TestFalse(TEXT("radial motion"), Rue::SystemView::OsculatingElementsFromState(FVector3d(4.0e8, 0.0, 0.0), FVector3d(500.0, 0.0, 0.0), Mu, 0.0, Elements));
		TestFalse(TEXT("above escape speed"), Rue::SystemView::OsculatingElementsFromState(FVector3d(4.0e8, 0.0, 0.0), FVector3d(0.0, 3000.0, 0.0), Mu, 0.0, Elements));
		TestFalse(TEXT("at the parent"), Rue::SystemView::OsculatingElementsFromState(FVector3d::ZeroVector, FVector3d(0.0, 1000.0, 0.0), Mu, 0.0, Elements));
		TestFalse(TEXT("no GM"), Rue::SystemView::OsculatingElementsFromState(FVector3d(4.0e8, 0.0, 0.0), FVector3d(0.0, 1000.0, 0.0), 0.0, 0.0, Elements));
		TestFalse(TEXT("non-finite"), Rue::SystemView::OsculatingElementsFromState(FVector3d(Rue::Tests::NaN(), 0.0, 0.0), FVector3d(0.0, 1000.0, 0.0), Mu, 0.0, Elements));
	});

	It(TEXT("draws a body placed by the Moon table or the N-body model on a line through it (ADR-020, F1)"), [this]()
	{
		struct FCase { const TCHAR* Name; ERueStateSource Source; FRueOrbitalElements Elements; double ParentGM; double BodyGM; };
		const FCase Cases[] = {
			{ TEXT("Moon from the Horizons table"), ERueStateSource::Table,
				MakeElements(3.844e8, 0.0549, FMath::DegreesToRadians(5.145), 2.1, 0.7, 1.3, 0.0), EarthGM, MoonGM },
			{ TEXT("Saturn from the N-body model"), ERueStateSource::NBody,
				MakeElements(1.4335e12, 0.0565, FMath::DegreesToRadians(2.485), 1.98, 5.92, 5.5, 0.0), SunGM, SaturnSystemGM },
		};
		for (const FCase& Case : Cases)
		{
			FRueStateVector Kepler;
			if (!TestTrue(FString::Printf(TEXT("%s: catalog orbit propagated"), Case.Name), Rue::Orbit::Propagate(Case.Elements, Case.ParentGM, ScenarioStartS, Kepler) == ERueOrbitStatus::Ok))
			{
				continue;
			}
			const double OrbitRadiusM = Kepler.PositionM.Size();
			const FRueBodyState State = OverriddenState(Kepler, Case.Source, 2.0, 1.01, 0.01 * OrbitRadiusM, 0.995);

			// Before F1 the catalog ellipse was drawn: it misses the drawn body (here by about 4 % of the orbit radius).
			TArray<FVector3d> CatalogPath;
			int32 CatalogBody = INDEX_NONE;
			Rue::Orbit::SampleOrbitPathAroundBody(Case.Elements, Case.ParentGM, ScenarioStartS, 192, CatalogPath, &CatalogBody);
			TestTrue(FString::Printf(TEXT("%s: the catalog ellipse misses the drawn body"), Case.Name),
				CatalogPath.IsValidIndex(CatalogBody) && FVector3d::Dist(CatalogPath[CatalogBody], State.PositionRelativeToParentM) > 0.01 * OrbitRadiusM);

			TArray<FVector3d> Path;
			int32 BodyIndex = INDEX_NONE;
			const bool bDrawn = Rue::SystemView::SampleDrawnOrbitPath(Case.Elements, Case.ParentGM, Case.BodyGM, State, ScenarioStartS, 192, Path, &BodyIndex);
			if (!TestTrue(FString::Printf(TEXT("%s: drawn, refined around the body"), Case.Name), bDrawn && Path.IsValidIndex(BodyIndex) && BodyIndex > 0 && BodyIndex < Path.Num() - 1))
			{
				continue;
			}
			TestTrue(ValueMessage(*FString::Printf(TEXT("%s: the line passes through the drawn body"), Case.Name), Path[BodyIndex], State.PositionRelativeToParentM),
				Path[BodyIndex].Equals(State.PositionRelativeToParentM, 1.0e-3));
			TestTrue(FString::Printf(TEXT("%s: closed loop"), Case.Name), Path[0].Equals(Path.Last(), 1.0));
			// The osculating ellipse of that state: along the body's motion, with the parent at a focus.
			const double TangentErrorRad = AngleRad(Path[BodyIndex + 1] - Path[BodyIndex], State.VelocityRelativeToParentMPerS);
			TestTrue(ValueMessage(*FString::Printf(TEXT("%s: the line runs along the body's velocity (rad)"), Case.Name), TangentErrorRad, 0.0), TangentErrorRad < 1.0e-5);
			FRueOrbitalElements Osculating;
			if (TestTrue(FString::Printf(TEXT("%s: bound state"), Case.Name), Rue::SystemView::OsculatingElementsFromState(State.PositionRelativeToParentM,
				State.VelocityRelativeToParentMPerS, Case.ParentGM + Case.BodyGM, ScenarioStartS, Osculating)))
			{
				const double PeriapsisM = Osculating.SemiMajorAxisM * (1.0 - Osculating.Eccentricity);
				const double ApoapsisM = Osculating.SemiMajorAxisM * (1.0 + Osculating.Eccentricity);
				bool bOnEllipse = true;
				for (const FVector3d& Point : Path)
				{
					bOnEllipse &= Point.Size() > PeriapsisM * (1.0 - 1.0e-9) && Point.Size() < ApoapsisM * (1.0 + 1.0e-9);
				}
				TestTrue(FString::Printf(TEXT("%s: every point between that ellipse's periapsis and apoapsis"), Case.Name), bOnEllipse);
			}
		}
	});

	It(TEXT("moves the catalog ellipse onto an overridden body whose state is no closed orbit"), [this]()
	{
		const FRueOrbitalElements Elements = MakeElements(3.844e8, 0.0549, FMath::DegreesToRadians(5.145), 2.1, 0.7, 1.3, 0.0);
		FRueStateVector Kepler;
		TestTrue(TEXT("catalog orbit propagated"), Rue::Orbit::Propagate(Elements, EarthGM, ScenarioStartS, Kepler) == ERueOrbitStatus::Ok);
		const FRueBodyState State = OverriddenState(Kepler, ERueStateSource::Table, 2.0, 1.01, 4.0e6, 3.0); // three times as fast: unbound
		TArray<FVector3d> CatalogPath;
		int32 CatalogBody = INDEX_NONE;
		Rue::Orbit::SampleOrbitPathAroundBody(Elements, EarthGM, ScenarioStartS, 192, CatalogPath, &CatalogBody);
		TArray<FVector3d> Path;
		int32 BodyIndex = INDEX_NONE;
		const bool bDrawn = Rue::SystemView::SampleDrawnOrbitPath(Elements, EarthGM, MoonGM, State, ScenarioStartS, 192, Path, &BodyIndex);
		if (!TestTrue(TEXT("drawn from the catalog elements"), bDrawn && Path.IsValidIndex(BodyIndex) && Path.Num() == CatalogPath.Num() && BodyIndex == CatalogBody))
		{
			return;
		}
		TestTrue(ValueMessage(TEXT("the line passes through the drawn body"), Path[BodyIndex], State.PositionRelativeToParentM),
			Path[BodyIndex].Equals(State.PositionRelativeToParentM, 1.0e-3));
		bool bTranslated = true;
		for (int32 Point = 0; Point < Path.Num(); ++Point)
		{
			bTranslated &= (Path[Point] - Path[BodyIndex]).Equals(CatalogPath[Point] - CatalogPath[CatalogBody], 1.0e-3);
		}
		TestTrue(TEXT("the catalog ellipse moved rigidly onto the body"), bTranslated);
	});

	It(TEXT("keeps the catalog line of a body that follows its catalog orbit"), [this]()
	{
		const FRueOrbitalElements Elements = MakeElements(1.496e11, 0.0167, 2.7e-7, 3.0, 1.8, -2.0, 0.0);
		FRueStateVector Kepler;
		TestTrue(TEXT("catalog orbit propagated"), Rue::Orbit::Propagate(Elements, SunGM, ScenarioStartS, Kepler) == ERueOrbitStatus::Ok);
		FRueBodyState State;
		State.bHasOrbit = true;
		State.bOrbitEvaluated = true;
		State.StateSource = ERueStateSource::Kepler;
		State.PositionRelativeToParentM = Kepler.PositionM;
		State.VelocityRelativeToParentMPerS = Kepler.VelocityMPerS;
		TArray<FVector3d> CatalogPath;
		Rue::Orbit::SampleOrbitPathAroundBody(Elements, SunGM, ScenarioStartS, 192, CatalogPath);
		TArray<FVector3d> Path;
		int32 BodyIndex = INDEX_NONE;
		const bool bDrawn = Rue::SystemView::SampleDrawnOrbitPath(Elements, SunGM, EarthGM, State, ScenarioStartS, 192, Path, &BodyIndex);
		if (!TestTrue(TEXT("drawn"), bDrawn && Path.IsValidIndex(BodyIndex) && Path.Num() == CatalogPath.Num()))
		{
			return;
		}
		TestTrue(ValueMessage(TEXT("through the body"), Path[BodyIndex], Kepler.PositionM), Path[BodyIndex].Equals(Kepler.PositionM, 1.0e-3));
		bool bSame = true;
		for (int32 Point = 0; Point < Path.Num(); ++Point)
		{
			bSame &= Path[Point].Equals(CatalogPath[Point], 1.0e-3);
		}
		TestTrue(TEXT("the catalog ellipse, unchanged"), bSame);
	});
}

BEGIN_DEFINE_SPEC(FRueAuditRenderingNearSurfaceSpec, "RUE.Audit.Rendering.NearSurface", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditRenderingNearSurfaceSpec)

void FRueAuditRenderingNearSurfaceSpec::Define()
{
	It(TEXT("finds a drawn globe's surface on its ellipsoid in every direction (F28)"), [this]()
	{
		const FVector3d JupiterRadiiM(71492000.0, 71492000.0, 66854000.0);
		TestEqual(TEXT("over the equator: the equatorial radius"), Rue::SystemView::DrawnRadiusAlongM(JupiterRadiiM, FVector3d(-1.0, 0.0, 0.0)), JupiterRadiiM.X, 1.0e-3);
		TestEqual(TEXT("over the north pole (any length of direction): the polar radius"), Rue::SystemView::DrawnRadiusAlongM(JupiterRadiiM, FVector3d(0.0, 0.0, 5.0)), JupiterRadiiM.Z, 1.0e-3);
		TestEqual(TEXT("over the south pole: the polar radius"), Rue::SystemView::DrawnRadiusAlongM(JupiterRadiiM, FVector3d(0.0, 0.0, -1.0)), JupiterRadiiM.Z, 1.0e-3);
		const FVector3d TriaxialM(3.0e6, 2.0e6, 1.0e6);
		bool bOnEllipsoid = true;
		for (int32 LatitudeDeg = -90; LatitudeDeg <= 90; LatitudeDeg += 15)
		{
			for (int32 LongitudeDeg = 0; LongitudeDeg < 360; LongitudeDeg += 30)
			{
				const FVector3d Direction = DirectionAt(LatitudeDeg, LongitudeDeg);
				const FVector3d PointM = Direction * Rue::SystemView::DrawnRadiusAlongM(TriaxialM, Direction);
				const double Level = FMath::Square(PointM.X / TriaxialM.X) + FMath::Square(PointM.Y / TriaxialM.Y) + FMath::Square(PointM.Z / TriaxialM.Z);
				bOnEllipsoid &= FMath::Abs(Level - 1.0) < 1.0e-12;
			}
		}
		TestTrue(TEXT("every point found lies on a triaxial ellipsoid"), bOnEllipsoid);
		TestEqual(TEXT("no direction: the largest semi-axis"), Rue::SystemView::DrawnRadiusAlongM(TriaxialM, FVector3d::ZeroVector), 3.0e6);
		TestEqual(TEXT("a non-finite direction: the largest semi-axis"), Rue::SystemView::DrawnRadiusAlongM(TriaxialM, FVector3d(Rue::Tests::NaN(), 0.0, 0.0)), 3.0e6);
		TestEqual(TEXT("unknown radii: the largest given"), Rue::SystemView::DrawnRadiusAlongM(FVector3d(1.0e6, 0.0, 1.0e6), FVector3d(1.0, 0.0, 0.0)), 1.0e6);
	});

	It(TEXT("shows the near-surface patch wherever the camera is inside a drawn globe, and over a flattened pole only near the mean sphere (F28)"), [this]()
	{
		TArray<FDrawnGlobe> Globes;
		if (!LoadDrawnGlobes(*this, Globes))
		{
			return;
		}
		int32 Flattened = 0;
		for (const FDrawnGlobe& Globe : Globes)
		{
			// A camera 1 m inside the drawn globe (single-sided: from inside it is not drawn) gets the patch, in every direction.
			bool bInsideGetsPatch = true;
			for (int32 LatitudeDeg = -90; LatitudeDeg <= 90; LatitudeDeg += 10)
			{
				for (int32 LongitudeDeg = 0; LongitudeDeg < 360; LongitudeDeg += 20)
				{
					const double DrawnM = Rue::SystemView::DrawnRadiusAlongM(Globe.RadiiM, DirectionAt(LatitudeDeg, LongitudeDeg));
					bInsideGetsPatch &= DrawnM - 1.0 - Globe.MeanM <= Rue::SystemView::PatchAltitudeThresholdM(PatchMaxAltitudeM, Globe.MeanM, DrawnM);
				}
			}
			TestTrue(FString::Printf(TEXT("%s: inside its drawn globe the camera gets the patch"), *Globe.Id), bInsideGetsPatch);
			// Over a pole below the mean sphere the patch keeps the M5 threshold (it is not raised by the equatorial bulge).
			const double M5ThresholdM = FMath::Min(PatchMaxAltitudeM, 0.1 * Globe.MeanM);
			if (Globe.RadiiM.Z < Globe.MeanM)
			{
				++Flattened;
				const double PolarThresholdM = Rue::SystemView::PatchAltitudeThresholdM(PatchMaxAltitudeM, Globe.MeanM,
					Rue::SystemView::DrawnRadiusAlongM(Globe.RadiiM, FVector3d(0.0, 0.0, -1.0)));
				TestTrue(FString::Printf(TEXT("%s: over its flattened pole the patch keeps the M5 threshold (%.0f m)"), *Globe.Id, PolarThresholdM),
					FMath::IsNearlyEqual(PolarThresholdM, M5ThresholdM, 1.0e-6));
			}
			// At the highest threshold (towards the largest semi-axis) the cap still covers 1.3 horizon radii (not held at 0.6 rad).
			const double HighestThresholdM = Rue::SystemView::PatchAltitudeThresholdM(PatchMaxAltitudeM, Globe.MeanM, Globe.RadiiM.GetMax());
			const double HorizonRad = Rue::SystemView::HorizonAngleRad(Globe.MeanM, HighestThresholdM);
			TestTrue(FString::Printf(TEXT("%s: the cap covers 1.3 horizon radii at the highest threshold (%.0f m: %.3f rad)"), *Globe.Id, HighestThresholdM, 1.3 * HorizonRad),
				FMath::IsNearlyEqual(Rue::SystemView::PatchCapRadiusRad(Globe.MeanM, HighestThresholdM), 1.3 * HorizonRad, 1.0e-12));
		}
		TestTrue(FString::Printf(TEXT("flattened globes checked (%d)"), Flattened), Flattened >= 2);

		// A camera at 1.02 x Jupiter's mean radius (the orbit camera's zoom limit before F28, which now keeps it outside the
		// drawn ellipsoid; the free camera and the ship still get there): inside the drawn equator it gets the patch; over
		// the pole, 4,456 km above the drawn globe, it sees that globe.
		if (const FDrawnGlobe* Jupiter = FindGlobe(Globes, TEXT("jupiter")))
		{
			const double AltitudeM = 0.02 * Jupiter->MeanM;
			TestTrue(TEXT("Jupiter at 1.02 x its mean radius over the equator: the patch"),
				AltitudeM <= Rue::SystemView::PatchAltitudeThresholdM(PatchMaxAltitudeM, Jupiter->MeanM, Rue::SystemView::DrawnRadiusAlongM(Jupiter->RadiiM, FVector3d(1.0, 0.0, 0.0))));
			TestTrue(TEXT("Jupiter at 1.02 x its mean radius over the pole: no patch"),
				AltitudeM > Rue::SystemView::PatchAltitudeThresholdM(PatchMaxAltitudeM, Jupiter->MeanM, Rue::SystemView::DrawnRadiusAlongM(Jupiter->RadiiM, FVector3d(0.0, 0.0, 1.0))));
		}
		else
		{
			AddError(TEXT("Jupiter is not in solar_system.json"));
		}
		TestTrue(TEXT("a sphere keeps the M5 threshold (0.1 radius)"), FMath::IsNearlyEqual(Rue::SystemView::PatchAltitudeThresholdM(PatchMaxAltitudeM, 1737400.0, 1737400.0), 173740.0, 1.0e-6));
	});

	It(TEXT("sinks every globe that has the patch below its lowest ground, along its largest semi-axis (F28)"), [this]()
	{
		TArray<FDrawnGlobe> Globes;
		if (!LoadDrawnGlobes(*this, Globes))
		{
			return;
		}
		for (const FDrawnGlobe& Globe : Globes)
		{
			const double LargestM = Globe.RadiiM.GetMax();
			const double Scale = Rue::SystemView::GlobeScaleUnderPatch(Globe.MeanM, LargestM, Globe.LowestTerrainM);
			const double LowestGroundM = Rue::SystemView::InsideBodyRadiusM(Globe.MeanM, Globe.LowestTerrainM);
			TestTrue(FString::Printf(TEXT("%s: the sunk globe's largest semi-axis (%.0f m) lies below the lowest ground (%.0f m)"), *Globe.Id, LargestM * Scale, LowestGroundM),
				LargestM * Scale < LowestGroundM);
			TestTrue(FString::Printf(TEXT("%s: by little more than the facets' 0.2 %%"), *Globe.Id), LargestM * Scale > 0.99 * LowestGroundM);
		}
		TestEqual(TEXT("unknown radii: unchanged"), Rue::SystemView::GlobeScaleUnderPatch(0.0, 0.0, 0.0), 1.0);
		TestEqual(TEXT("never below half size"), Rue::SystemView::GlobeScaleUnderPatch(1.0e6, 4.0e6, 0.0), 0.5);
	});

	It(TEXT("rebuilds the near-surface patch before it falls short of the horizon, without rebuilding it every frame (F28)"), [this]()
	{
		TestTrue(TEXT("the horizon from one radius up: 60 deg"), FMath::IsNearlyEqual(Rue::SystemView::HorizonAngleRad(1.0e6, 1.0e6), UE_DOUBLE_PI / 3.0, 1.0e-12));
		TArray<FDrawnGlobe> Globes;
		if (!LoadDrawnGlobes(*this, Globes))
		{
			return;
		}
		for (const FDrawnGlobe& Globe : Globes)
		{
			const double ThresholdM = Rue::SystemView::PatchAltitudeThresholdM(PatchMaxAltitudeM, Globe.MeanM, Globe.RadiiM.GetMax());
			// A cap just built is kept, from 500 m (the lowest altitude it is sized for) up to the threshold.
			bool bFreshKept = true;
			for (double AltitudeM = 500.0; AltitudeM <= ThresholdM; AltitudeM *= 1.25)
			{
				bFreshKept &= !Rue::SystemView::NeedsPatchRebuild(Rue::SystemView::PatchCapRadiusRad(Globe.MeanM, AltitudeM), AltitudeM, 0.0, Globe.MeanM, AltitudeM);
			}
			TestTrue(FString::Printf(TEXT("%s: a cap just built is not rebuilt"), *Globe.Id), bFreshKept);
			// Built at a quarter of the threshold: a 30 % climb or a sideways move of 0.1 cap radii alone keeps the cap; both
			// together leave it short of 1.1 horizon radii on one side, so it is rebuilt.
			const double BuiltM = 0.25 * ThresholdM;
			const double CapRad = Rue::SystemView::PatchCapRadiusRad(Globe.MeanM, BuiltM);
			TestFalse(FString::Printf(TEXT("%s: a 30 %% climb alone keeps the cap"), *Globe.Id), Rue::SystemView::NeedsPatchRebuild(CapRad, BuiltM, 0.0, Globe.MeanM, 1.3 * BuiltM));
			TestFalse(FString::Printf(TEXT("%s: a sideways move of 0.1 cap radii alone keeps it"), *Globe.Id), Rue::SystemView::NeedsPatchRebuild(CapRad, BuiltM, 0.1 * CapRad, Globe.MeanM, BuiltM));
			TestTrue(FString::Printf(TEXT("%s: both together rebuild it"), *Globe.Id), Rue::SystemView::NeedsPatchRebuild(CapRad, BuiltM, 0.1 * CapRad, Globe.MeanM, 1.3 * BuiltM));
			// The M5 rules stay: a sideways move of 0.15 cap radii, the altitude doubled or halved.
			TestTrue(FString::Printf(TEXT("%s: moved 0.16 cap radii"), *Globe.Id), Rue::SystemView::NeedsPatchRebuild(CapRad, BuiltM, 0.16 * CapRad, Globe.MeanM, BuiltM));
			TestTrue(FString::Printf(TEXT("%s: the altitude halved"), *Globe.Id), Rue::SystemView::NeedsPatchRebuild(CapRad, BuiltM, 0.0, Globe.MeanM, 0.49 * BuiltM));
		}
		// One radius up the cap is held at 0.6 rad, short of 1.1 horizon radii even when new: it is not rebuilt every frame.
		const double HeldCapRad = Rue::SystemView::PatchCapRadiusRad(1.0e6, 1.0e6);
		TestEqual(TEXT("the cap is held at 0.6 rad"), HeldCapRad, 0.6, 1.0e-12);
		TestFalse(TEXT("a cap held at its limit is not rebuilt for falling short"), Rue::SystemView::NeedsPatchRebuild(HeldCapRad, 1.0e6, 0.0, 1.0e6, 1.0e6));
	});

	It(TEXT("keeps a basin's ground an occluder: inside a body only below its deepest terrain (F30)"), [this]()
	{
		TArray<FDrawnGlobe> Globes;
		const FDrawnGlobe* Moon = LoadDrawnGlobes(*this, Globes) ? FindGlobe(Globes, TEXT("moon")) : nullptr;
		if (!TestNotNull(TEXT("the Moon with its elevation grid"), Moon) || !TestTrue(TEXT("its deepest terrain lies below the mean sphere"), Moon->LowestTerrainM < 0.0))
		{
			return;
		}
		const double InsideM = Rue::SystemView::InsideBodyRadiusM(Moon->MeanM, Moon->LowestTerrainM);
		TestEqual(TEXT("the Moon: inside below its deepest terrain"), InsideM, Moon->MeanM + Moon->LowestTerrainM);
		// The exploration scenario's landing (-738 m) and Tycho's floor (-2,322 m), with the chase camera 8 m above the ship.
		for (const double GroundM : { -738.0, -2322.0 })
		{
			const double CameraDistanceM = Moon->MeanM + GroundM + 8.0;
			TestTrue(FString::Printf(TEXT("a camera on the ground at %.0f m is below the mean sphere"), GroundM), CameraDistanceM < Moon->MeanM);
			TestTrue(FString::Printf(TEXT("and still outside the body, so the ground hides the markers below the horizon (%.0f m)"), GroundM), CameraDistanceM > InsideM);
		}
		TestEqual(TEXT("no relief: the mean sphere"), Rue::SystemView::InsideBodyRadiusM(6371000.0, 0.0), 6371000.0);
		TestEqual(TEXT("terrain above the datum everywhere: the mean sphere"), Rue::SystemView::InsideBodyRadiusM(6371000.0, 150.0), 6371000.0);
	});
}

BEGIN_DEFINE_SPEC(FRueAuditRenderingShipLightSpec, "RUE.Audit.Rendering.ShipLights", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditRenderingShipLightSpec)

void FRueAuditRenderingShipLightSpec::Define()
{
	It(TEXT("lights the scene with the player's ship only while it is flown or parked near the camera (F29)"), [this]()
	{
		TestTrue(TEXT("flown"), ARueSpacecraftView::ShipLightsScene(true, false, 0.0));
		TestTrue(TEXT("parked beside the camera (stepped out)"), ARueSpacecraftView::ShipLightsScene(false, true, 40.0));
		TestFalse(TEXT("parked on the Moon while the camera is at the station"), ARueSpacecraftView::ShipLightsScene(false, true, 3.8e8));
		TestFalse(TEXT("parked just beyond the range"), ARueSpacecraftView::ShipLightsScene(false, true, 1.001 * ARueSpacecraftView::ParkedShipLightRangeM));
		TestFalse(TEXT("no ship"), ARueSpacecraftView::ShipLightsScene(false, false, 0.0));
		TestFalse(TEXT("unknown distance"), ARueSpacecraftView::ShipLightsScene(false, true, Rue::Tests::NaN()));
		TestEqual(TEXT("the range is the V re-entry range (100 km)"), ARueSpacecraftView::ParkedShipLightRangeM, 1.0e5);
		TestFalse(TEXT("no pawn"), ARueSpacecraftView::IsShipLightingScene(nullptr));
	});
}

BEGIN_DEFINE_SPEC(FRueAuditRenderingCatalogStarSpec, "RUE.Audit.Galaxy.CatalogStarPrecision", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditRenderingCatalogStarSpec)

void FRueAuditRenderingCatalogStarSpec::Define()
{
	// The galactocentric frame of the profile (the Sun 8,178 pc from the centre, 20.8 pc above the plane), a star like
	// Betelgeuse 131 pc away, and the fly-to's stand-off from a catalogue star: 4 solar radii (9e-8 pc).
	const FVector3d SunPc(-8178.0, 0.0, 20.8);
	const FVector3d StarPc = SunPc + FVector3d(0.3, 0.9, 0.12).GetSafeNormal() * 131.06;
	const double StandOffPc = 4.0 * SolarRadiusM / Rue::Units::MetersPerParsec;
	const FVector3d ArrivalPc = StarPc + FVector3d(-0.5, 0.2, 0.84).GetSafeNormal() * StandOffPc;

	It(TEXT("cannot place the star from the stand-off with the Sun as the anchor, so it re-anchors there"), [this, SunPc, StarPc, ArrivalPc]()
	{
		const double ErrorRad = AngleRad(GpuSpriteVectorPc(SunPc, ArrivalPc, StarPc), StarPc - ArrivalPc);
		TestTrue(ValueMessage(TEXT("Sun-relative float offsets lose the star (rad)"), ErrorRad, 0.0), ErrorRad > 1.0e-2);
		FVector3d AnchorPc = SunPc;
		TestTrue(TEXT("the layer is re-anchored at the camera"), Rue::GalaxyView::ChooseCatalogAnchor(ArrivalPc, SunPc, SunPc, (StarPc - ArrivalPc).Size(), AnchorPc)
			&& AnchorPc == ArrivalPc);
		const double AnchoredErrorRad = AngleRad(GpuSpriteVectorPc(AnchorPc, ArrivalPc, StarPc), StarPc - ArrivalPc);
		TestTrue(ValueMessage(TEXT("anchored at the camera, the star is where it is (rad)"), AnchoredErrorRad, 0.0), AnchoredErrorRad < 1.0e-6);
	});

	It(TEXT("keeps the star within 1e-4 rad of its true direction all along a fly-to (F55)"), [this, SunPc, StarPc, ArrivalPc]()
	{
		FVector3d AnchorPc = SunPc;
		int32 Reanchors = 0;
		double WorstRad = 0.0;
		constexpr int32 Steps = 400;
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			// Each step closes a tenth of the remaining way: from the Sun down to the stand-off.
			const FVector3d CameraPc = Step == Steps - 1 ? ArrivalPc : SunPc + (ArrivalPc - SunPc) * (1.0 - FMath::Pow(0.9, static_cast<double>(Step)));
			FVector3d NewAnchorPc = AnchorPc;
			if (Rue::GalaxyView::ChooseCatalogAnchor(CameraPc, AnchorPc, SunPc, (StarPc - CameraPc).Size(), NewAnchorPc))
			{
				AnchorPc = NewAnchorPc;
				++Reanchors;
			}
			WorstRad = FMath::Max(WorstRad, AngleRad(GpuSpriteVectorPc(AnchorPc, CameraPc, StarPc), StarPc - CameraPc));
		}
		TestTrue(ValueMessage(TEXT("worst direction error of the sprite (rad)"), WorstRad, 0.0), WorstRad < 1.0e-4);
		TestTrue(FString::Printf(TEXT("a few re-anchors, not one per frame (%d)"), Reanchors), Reanchors >= 1 && Reanchors <= 10);
	});

	It(TEXT("keeps the Sun as the anchor in the Solar System and far beyond the catalogue"), [this, SunPc]()
	{
		const FVector3d NearEarthPc = SunPc + FVector3d(Rue::Units::MetersPerAstronomicalUnit / Rue::Units::MetersPerParsec, 0.0, 0.0);
		TestFalse(TEXT("1 au from the Sun (nearest catalogue star 1.3 pc away)"), Rue::GalaxyView::NeedsCatalogReanchor(NearEarthPc, SunPc, NearestCatalogStarFromSunPc));
		TestFalse(TEXT("at Andromeda (every catalogue star 780 kpc away)"), Rue::GalaxyView::NeedsCatalogReanchor(SunPc + FVector3d(0.0, 7.8e5, 0.0), SunPc, 7.8e5));
		TestFalse(TEXT("an unknown distance never re-anchors"), Rue::GalaxyView::NeedsCatalogReanchor(NearEarthPc, SunPc, Rue::Tests::NaN()));
		FVector3d AnchorPc = SunPc;
		TestFalse(TEXT("1 au from the Sun: the Sun stays the anchor"), Rue::GalaxyView::ChooseCatalogAnchor(NearEarthPc, SunPc, SunPc, NearestCatalogStarFromSunPc, AnchorPc));
		TestFalse(TEXT("at Andromeda: the Sun stays the anchor"), Rue::GalaxyView::ChooseCatalogAnchor(SunPc + FVector3d(0.0, 7.8e5, 0.0), SunPc, SunPc, 7.8e5, AnchorPc));
		TestTrue(TEXT("and the anchor chosen is the Sun"), AnchorPc == SunPc);
	});

	It(TEXT("packs the layer around the Sun again once the camera is back within its reach (F55)"), [this, SunPc, StarPc, ArrivalPc, StandOffPc]()
	{
		// Anchored at the stand-off: kept while the camera stays near the star, the Sun again on the way home and at home.
		FVector3d AnchorPc = ArrivalPc;
		TestFalse(TEXT("at the stand-off: the anchor is kept"), Rue::GalaxyView::ChooseCatalogAnchor(ArrivalPc, ArrivalPc, SunPc, StandOffPc, AnchorPc));
		TestTrue(TEXT("and it is the stand-off"), AnchorPc == ArrivalPc);
		const FVector3d HalfPcAwayPc = StarPc + (SunPc - StarPc).GetSafeNormal() * 0.5;
		TestFalse(TEXT("0.5 pc from the star (the Sun 131 pc away, out of reach): the anchor is kept"),
			Rue::GalaxyView::ChooseCatalogAnchor(HalfPcAwayPc, ArrivalPc, SunPc, 0.5, AnchorPc));
		const FVector3d TenPcAwayPc = StarPc + (SunPc - StarPc).GetSafeNormal() * 10.0;
		TestTrue(TEXT("10 pc from the star (the Sun within reach): around the Sun again"), Rue::GalaxyView::ChooseCatalogAnchor(TenPcAwayPc, ArrivalPc, SunPc, 10.0, AnchorPc)
			&& AnchorPc == SunPc);
		const FVector3d NearEarthPc = SunPc + FVector3d(Rue::Units::MetersPerAstronomicalUnit / Rue::Units::MetersPerParsec, 0.0, 0.0);
		TestTrue(TEXT("back in the Solar System: around the Sun, exactly as packed before F55"),
			Rue::GalaxyView::ChooseCatalogAnchor(NearEarthPc, ArrivalPc, SunPc, NearestCatalogStarFromSunPc, AnchorPc) && AnchorPc == SunPc);
		TestTrue(TEXT("an unknown distance falls back to the Sun"), Rue::GalaxyView::ChooseCatalogAnchor(ArrivalPc, ArrivalPc, SunPc, Rue::Tests::NaN(), AnchorPc)
			&& AnchorPc == SunPc);
	});

	It(TEXT("follows the nearest star's proper motion within about a pixel"), [this, StandOffPc]()
	{
		TestFalse(TEXT("half the allowed drift"), Rue::GalaxyView::NeedsCatalogRefresh(0.5 * Rue::GalaxyView::CatalogMaxRelativeDrift * StandOffPc, StandOffPc));
		TestTrue(TEXT("twice the allowed drift"), Rue::GalaxyView::NeedsCatalogRefresh(2.0 * Rue::GalaxyView::CatalogMaxRelativeDrift * StandOffPc, StandOffPc));
		// Betelgeuse crosses the sky at about 19 km/s: a day of its motion is a large part of the stand-off.
		TestTrue(TEXT("a day of Betelgeuse's motion at the stand-off"), Rue::GalaxyView::NeedsCatalogRefresh(19.0e3 * 86400.0 / Rue::Units::MetersPerParsec, StandOffPc));
	});
}

// ---------------------------------------------------------------------------------------------------------------------
// Runtime regression: the rules above wired into the views of the shared game session (Tools/test.ps1 -Runtime), at Sol
// with the clock paused, so the bodies do not move under the placement steps.

namespace
{
	FRueObjectId RenderingAuditId(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	struct FRenderingAuditSession
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		URueUniverseSubsystem* Universe = nullptr;
		URueSimulationSubsystem* Simulation = nullptr;
		URueClockSubsystem* Clock = nullptr;
		ARueSystemView* SystemView = nullptr;
		ARueGalaxyView* GalaxyView = nullptr;

		static FRenderingAuditSession Get()
		{
			FRenderingAuditSession S;
			S.World = Rue::Tests::RuntimeScenarioWorld();
			if (S.World)
			{
				S.Controller = Cast<ARuePlayerController>(S.World->GetFirstPlayerController());
				S.Pawn = S.Controller ? S.Controller->GetExplorerPawn() : nullptr;
				S.Universe = S.World->GetGameInstance() ? S.World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
				S.Simulation = S.World->GetSubsystem<URueSimulationSubsystem>();
				S.Clock = S.World->GetSubsystem<URueClockSubsystem>();
				S.SystemView = S.Controller ? S.Controller->GetSystemView() : nullptr;
				S.GalaxyView = S.Controller ? S.Controller->GetGalaxyView() : nullptr;
			}
			return S;
		}

		bool IsValid() const { return Controller && Pawn && Universe && Simulation && Clock && SystemView && GalaxyView; }

		int32 IndexOf(const TCHAR* Id) const { return Simulation->GetEphemeris().FindIndex(RenderingAuditId(Id)); }

		const FRueBodyPlacement* Placement(const TCHAR* Id) const
		{
			return SystemView->GetPlacements().FindByPredicate([Id](const FRueBodyPlacement& P) { return P.Id.ToString() == Id; });
		}

		double MeanRadiusOf(const TCHAR* Id) const
		{
			const int32 Index = IndexOf(Id);
			return Index == INDEX_NONE ? 0.0 : Simulation->GetEphemeris().GetRecord(Index).MeanRadiusM.Get(0.0);
		}

		/** Semi-axes of the body's drawn ellipsoid (m): the catalog's radii, else its mean sphere. */
		FVector3d RadiiOf(const TCHAR* Id) const
		{
			const int32 Index = IndexOf(Id);
			if (Index == INDEX_NONE)
			{
				return FVector3d::ZeroVector;
			}
			const FRueCelestialBodyRecord& Record = Simulation->GetEphemeris().GetRecord(Index);
			return Record.Radii.IsSet() ? FVector3d(Record.Radii->EquatorialAM, Record.Radii->EquatorialBM, Record.Radii->PolarM) : FVector3d(MeanRadiusOf(Id));
		}

		/** Puts the free camera OffsetBodyFixedM from a body's centre, in the body's own axes, looking along the local horizontal. */
		bool PlaceFreeCamera(FAutomationTestBase& Test, const TCHAR* Body, const FVector3d& OffsetBodyFixedM) const
		{
			const FRueBodyState* State = Simulation->FindState(RenderingAuditId(Body));
			if (!Test.TestNotNull(FString::Printf(TEXT("%s: state"), Body), State))
			{
				return false;
			}
			FRueSavedView View;
			View.Mode = ERueSavedViewMode::Free;
			View.AnchorId = RenderingAuditId(Body);
			View.OffsetFromAnchorM = State->BodyToEcliptic.RotateVector(OffsetBodyFixedM);
			const FVector3d Up = View.OffsetFromAnchorM.GetSafeNormal();
			View.LookDirection = Up.Cross(FMath::Abs(Up.Z) < 0.9 ? FVector3d(0.0, 0.0, 1.0) : FVector3d(1.0, 0.0, 0.0)).GetSafeNormal();
			FString Error;
			const bool bPlaced = Pawn->ApplyView(View, &Error);
			return Test.TestTrue(FString::Printf(TEXT("%s: free camera placed %s"), Body, *Error), bPlaced);
		}
	};

	struct FRenderingAuditState
	{
		/** World scales of a globe and of its atmosphere shell drawn with the near-surface patch (to compare without it). */
		FVector GlobeScaleWithPatch = FVector::ZeroVector;
		FVector AtmosphereScaleWithPatch = FVector::ZeroVector;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueRenderingAuditScenarioTest, "RUE.Runtime.RenderingAuditScenario",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueRenderingAuditScenarioTest::RunTest(const FString& Parameters)
{
	const FRenderingAuditSession Start = FRenderingAuditSession::Get();
	if (!TestTrue(TEXT("game world, controller, pawn, views and subsystems"), Start.IsValid()))
	{
		return false;
	}
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("renderingaudit"))))
	{
		return false;
	}
	TestTrue(TEXT("at Sol"), Start.Controller->ReturnToSol());
	Start.Clock->ApplyControl(TEXT("RenderingAuditScenario"), [](FRueSimulationClock& Clock) { Clock.Pause(); return ERueClockResult::Ok; });
	FAutomationTestBase* Test = this;
	const TSharedRef<FRenderingAuditState> State = MakeShared<FRenderingAuditState>();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f)); // the views rebuild on their next tick

	// 1) F28: 1,000 km above Jupiter's mean sphere. Over the equator the camera is inside the drawn (oblate, single-sided)
	//    globe: it gets the near-surface patch, and the globe sinks below it. Over the pole, 4,057 km above the drawn
	//    globe, there is no patch and the globe is drawn at its size.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		S.PlaceFreeCamera(*Test, TEXT("jupiter"), FVector3d(S.MeanRadiusOf(TEXT("jupiter")) + 1.0e6, 0.0, 0.0));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		const FRueBodyPlacement* Jupiter = S.Placement(TEXT("jupiter"));
		Test->TestEqual(TEXT("F28: over Jupiter's equator, inside its drawn globe, the near-surface patch is shown"), S.SystemView->GetSurfacePatchBodyIndex(), S.IndexOf(TEXT("jupiter")));
		Test->TestTrue(TEXT("Jupiter is drawn there"), Jupiter && Jupiter->bMeshVisible);
		S.SystemView->GetBodyDrawScales(S.IndexOf(TEXT("jupiter")), State->GlobeScaleWithPatch, State->AtmosphereScaleWithPatch);
		S.PlaceFreeCamera(*Test, TEXT("jupiter"), FVector3d(0.0, 0.0, S.MeanRadiusOf(TEXT("jupiter")) + 1.0e6));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		const FRueBodyPlacement* Jupiter = S.Placement(TEXT("jupiter"));
		Test->TestEqual(TEXT("F28: over Jupiter's pole, far above its drawn globe, no patch"), S.SystemView->GetSurfacePatchBodyIndex(), static_cast<int32>(INDEX_NONE));
		Test->TestTrue(TEXT("Jupiter is drawn there"), Jupiter && Jupiter->bMeshVisible);
		FVector GlobeScale = FVector::ZeroVector;
		FVector AtmosphereScale = FVector::ZeroVector;
		S.SystemView->GetBodyDrawScales(S.IndexOf(TEXT("jupiter")), GlobeScale, AtmosphereScale);
		// Both views are at true scale (70,911 km from the centre): the globe's scales differ only by the sink.
		const double ExpectedSink = Rue::SystemView::GlobeScaleUnderPatch(S.MeanRadiusOf(TEXT("jupiter")), S.RadiiOf(TEXT("jupiter")).GetMax(), 0.0);
		const double Sink = GlobeScale.X > 0.0 ? State->GlobeScaleWithPatch.X / GlobeScale.X : 0.0;
		Test->TestTrue(FString::Printf(TEXT("with the patch, Jupiter's globe was sunk below it (x %.6f, expected %.6f)"), Sink, ExpectedSink),
			FMath::IsNearlyEqual(Sink, ExpectedSink, 1.0e-9));
		return true;
	}));

	// 2) F97: 100 km above Mars the near-surface patch is shown and only the solid globe sinks below it; the atmosphere
	//    shell keeps 1.025 x the true radii, as 300 km up without the patch.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		S.PlaceFreeCamera(*Test, TEXT("mars"), FVector3d(S.MeanRadiusOf(TEXT("mars")) + 1.0e5, 0.0, 0.0));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		Test->TestEqual(TEXT("near-surface patch on Mars 100 km up"), S.SystemView->GetSurfacePatchBodyIndex(), S.IndexOf(TEXT("mars")));
		S.SystemView->GetBodyDrawScales(S.IndexOf(TEXT("mars")), State->GlobeScaleWithPatch, State->AtmosphereScaleWithPatch);
		S.PlaceFreeCamera(*Test, TEXT("mars"), FVector3d(S.MeanRadiusOf(TEXT("mars")) + 3.0e5, 0.0, 0.0));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		Test->TestEqual(TEXT("no patch 300 km above Mars"), S.SystemView->GetSurfacePatchBodyIndex(), static_cast<int32>(INDEX_NONE));
		FVector GlobeScale = FVector::ZeroVector;
		FVector AtmosphereScale = FVector::ZeroVector;
		S.SystemView->GetBodyDrawScales(S.IndexOf(TEXT("mars")), GlobeScale, AtmosphereScale);
		if (!Test->TestTrue(TEXT("Mars's globe and atmosphere shell are drawn at both heights"), GlobeScale.X > 0.0 && AtmosphereScale.X > 0.0
			&& State->GlobeScaleWithPatch.X > 0.0 && State->AtmosphereScaleWithPatch.X > 0.0))
		{
			return true;
		}
		const FRueReliefMap* Relief = S.Universe->FindReliefMap(RenderingAuditId(TEXT("mars")));
		const double LowestTerrainM = Relief && Relief->HasHeights() ? static_cast<double>(Relief->MinHeightM) : 0.0;
		const double ExpectedSink = Rue::SystemView::GlobeScaleUnderPatch(S.MeanRadiusOf(TEXT("mars")), S.RadiiOf(TEXT("mars")).GetMax(), LowestTerrainM);
		const double Sink = State->GlobeScaleWithPatch.X / GlobeScale.X;
		Test->TestTrue(FString::Printf(TEXT("with the patch, Mars's globe sinks below its deepest terrain (x %.6f, expected %.6f)"), Sink, ExpectedSink),
			FMath::IsNearlyEqual(Sink, ExpectedSink, 1.0e-9));
		Test->TestTrue(FString::Printf(TEXT("F97: its atmosphere shell does not (x %.6f)"), State->AtmosphereScaleWithPatch.X / AtmosphereScale.X),
			State->AtmosphereScaleWithPatch.Equals(AtmosphereScale, 1.0e-6 * AtmosphereScale.X));
		Test->TestTrue(FString::Printf(TEXT("the shell is 1.025 x the globe (%.6f)"), AtmosphereScale.X / GlobeScale.X), FMath::IsNearlyEqual(AtmosphereScale.X / GlobeScale.X, 1.025, 1.0e-9));
		return true;
	}));

	// 3) F30: 500 m above the floor of Tycho, below the Moon's mean sphere. The Moon stays drawn, as the occluder whose disc
	//    hides the markers below the horizon (ADR-021).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		const FRueReliefMap* Relief = S.Universe->FindReliefMap(RenderingAuditId(TEXT("moon")));
		if (!Test->TestTrue(TEXT("lunar elevation grid"), Relief && Relief->HasHeights()))
		{
			return true;
		}
		const double GroundM = Rue::Relief::SampleHeightAtM(*Relief, -43.31, -11.36);
		Test->TestTrue(FString::Printf(TEXT("Tycho's floor lies below the mean sphere (%.0f m)"), GroundM), GroundM < -1500.0);
		S.PlaceFreeCamera(*Test, TEXT("moon"), Rue::Relief::DirectionFromLatLon(-43.31, -11.36) * (S.MeanRadiusOf(TEXT("moon")) + GroundM + 500.0));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		const FRueBodyPlacement* Moon = S.Placement(TEXT("moon"));
		const FRueBodyState* MoonState = S.Simulation->FindState(RenderingAuditId(TEXT("moon")));
		if (!Test->TestNotNull(TEXT("Moon placement"), Moon) || !Test->TestNotNull(TEXT("Moon state"), MoonState))
		{
			return true;
		}
		const double MeanM = S.MeanRadiusOf(TEXT("moon"));
		Test->TestTrue(FString::Printf(TEXT("the camera is in the basin, below the mean sphere (%.0f m)"), Moon->DistanceM - MeanM), Moon->DistanceM < MeanM - 1000.0);
		Test->TestEqual(TEXT("near-surface patch on the Moon"), S.SystemView->GetSurfacePatchBodyIndex(), S.IndexOf(TEXT("moon")));
		Test->TestTrue(TEXT("F30: the Moon stays drawn, an occluder"), Moon->bMeshVisible);
		Test->TestTrue(FString::Printf(TEXT("its disc covers the sky below the horizon (%.9f rad)"), Moon->AngularRadiusRad), Moon->AngularRadiusRad >= UE_DOUBLE_HALF_PI - 1.0e-9);
		const FVector3d Up = (S.Pawn->GetCameraPositionM() - MoonState->PositionM).GetSafeNormal();
		const FVector3d Level = Up.Cross(FMath::Abs(Up.Z) < 0.9 ? FVector3d(0.0, 0.0, 1.0) : FVector3d(1.0, 0.0, 0.0)).GetSafeNormal();
		const double TiltRad = FMath::DegreesToRadians(10.0);
		for (const bool bBelow : { true, false })
		{
			const FVector3d Direction = Level * FMath::Cos(TiltRad) + Up * (bBelow ? -FMath::Sin(TiltRad) : FMath::Sin(TiltRad));
			const FVector MarkerUU(Rue::ScaledSpace::DomainDirectionToUnreal(Direction));
			const bool bHidden = Moon->bMeshVisible && Rue::Hud::IsOccluded(MarkerUU, 1.0e11, Moon->PositionUU, Moon->AngularRadiusRad, Moon->DistanceM);
			Test->TestTrue(bBelow ? TEXT("a marker 10 deg below the horizon is hidden by the ground") : TEXT("a marker 10 deg above the horizon is shown"), bHidden == bBelow);
		}
		return true;
	}));

	// 4) F31: 25 m from the station's centre, within its 38.45 m bounding radius, beside its open structure (the free camera
	//    keeps above Earth's surface only). The mesh stays drawn and the station hides no marker.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		FRenderingAuditSession::Get().PlaceFreeCamera(*Test, TEXT("fictional.tessera-station"), FVector3d(25.0, 0.0, 0.0));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		const FRueBodyPlacement* Station = S.Placement(TEXT("fictional.tessera-station"));
		const FRueBodyPlacement* Earth = S.Placement(TEXT("earth"));
		if (!Test->TestNotNull(TEXT("station placement"), Station) || !Test->TestNotNull(TEXT("Earth placement"), Earth))
		{
			return true;
		}
		const double BoundM = S.MeanRadiusOf(TEXT("fictional.tessera-station"));
		Test->TestTrue(FString::Printf(TEXT("the camera is within the station's bounding radius (%.1f m of %.2f m)"), Station->DistanceM, BoundM), Station->DistanceM < BoundM);
		Test->TestTrue(TEXT("F31: the station's mesh stays drawn around the camera"), Station->bMeshVisible);
		Test->TestEqual(TEXT("and its placement has no occluding disc there"), Station->AngularRadiusRad, 0.0);
		Test->TestFalse(TEXT("Earth's marker is not hidden by the station"), Station->bMeshVisible
			&& Rue::Hud::IsOccluded(Earth->PositionUU, Earth->DistanceM, Station->PositionUU, Station->AngularRadiusRad, Station->DistanceM));
		return true;
	}));

	// 5) F55: where a fly-to from the Solar System stops at Betelgeuse (4 nominal radii from it, on the Sun's side), the
	//    real-sky layer is packed around the camera, and the star's sprite, as the GPU adds it in float, lies on its marker.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		FVector3d PositionM = FVector3d::ZeroVector;
		double RadiusM = 0.0;
		if (!Test->TestTrue(TEXT("Betelgeuse located"), S.Universe->LocateGalaxyObject(RenderingAuditId(TEXT("hip.27989")), PositionM, RadiusM)))
		{
			return true;
		}
		FRueSavedView View;
		View.Mode = ERueSavedViewMode::Free;
		View.AnchorId = RenderingAuditId(TEXT("hip.27989"));
		View.OffsetFromAnchorM = -PositionM.GetSafeNormal() * (4.0 * RadiusM);
		View.LookDirection = PositionM.GetSafeNormal();
		FString Error;
		const bool bPlaced = S.Pawn->ApplyView(View, &Error);
		Test->TestTrue(TEXT("free camera at Betelgeuse's stand-off ") + Error, bPlaced);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		const int32 StarIndex = S.Universe->GetStarCatalog().GetStars().IndexOfByPredicate([](const FRueCatalogStar& Star) { return Star.Hip == 27989; });
		const FVector3d CameraM = S.Pawn->GetCameraPositionM();
		const FVector3d CameraPc = S.Universe->SystemToGalactocentricPc(CameraM);
		FVector3d DrawnPc = FVector3d::ZeroVector;
		FVector3d TruePc = FVector3d::ZeroVector;
		FVector3d AnchorPc = FVector3d::ZeroVector;
		FVector3d MarkerM = FVector3d::ZeroVector;
		double RadiusM = 0.0;
		if (!Test->TestTrue(TEXT("Betelgeuse has a sprite in the real-sky layer"), StarIndex != INDEX_NONE && S.GalaxyView->GetCatalogStarSpriteVectorsPc(StarIndex, CameraPc, DrawnPc, TruePc))
			|| !Test->TestTrue(TEXT("Betelgeuse located"), S.Universe->LocateGalaxyObject(RenderingAuditId(TEXT("hip.27989")), MarkerM, RadiusM))
			|| !Test->TestTrue(TEXT("the real-sky layer has an anchor"), S.GalaxyView->GetCatalogAnchorPc(AnchorPc)))
		{
			return true;
		}
		Test->AddInfo(FString::Printf(TEXT("Betelgeuse %.3g pc from the camera; the layer's anchor %.3g pc from the camera"), TruePc.Size(), (AnchorPc - CameraPc).Size()));
		Test->TestTrue(TEXT("F55: the layer is packed around the camera, not the Sun 131 pc away"),
			(AnchorPc - CameraPc).Size() <= Rue::GalaxyView::CatalogAnchorReach * TruePc.Size());
		const double SpriteErrorRad = AngleRad(DrawnPc, TruePc);
		Test->TestTrue(ValueMessage(TEXT("F55: the sprite, as the GPU adds it in float, points at the star (rad)"), SpriteErrorRad, 0.0), SpriteErrorRad < 1.0e-4);
		const double MarkerErrorRad = AngleRad(TruePc, Rue::ScaledSpace::DomainDirectionToUnreal(MarkerM - CameraM));
		Test->TestTrue(ValueMessage(TEXT("and lies on the star's marker (rad)"), MarkerErrorRad, 0.0), MarkerErrorRad < 1.0e-3);
		return true;
	}));

	// Clean up for the following runtime tests; back home the real-sky layer is packed around the Sun again (F55).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		if (S.IsValid())
		{
			S.Controller->ReturnToSol();
			S.Clock->ApplyControl(TEXT("RenderingAuditScenarioRestore"), [](FRueSimulationClock& Clock) { Clock.Resume(); return Clock.SetRate(1.0); });
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FRenderingAuditSession S = FRenderingAuditSession::Get();
		FVector3d AnchorPc = FVector3d::ZeroVector;
		Test->TestTrue(TEXT("F55: back in the Solar System the real-sky layer is anchored at the Sun again"),
			S.IsValid() && S.GalaxyView->GetCatalogAnchorPc(AnchorPc) && AnchorPc == S.Universe->GetGalacticFrame().GetSunPositionPc());
		Rue::Tests::EndRuntimeScenario(TEXT("renderingaudit"));
		return true;
	}));
	return true;
}

#endif
