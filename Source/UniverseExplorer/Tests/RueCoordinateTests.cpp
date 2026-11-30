#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueCoordinateFrames.h"

using Rue::Tests::ValueMessage;
using Rue::Tests::VectorNearlyEqual;

namespace
{
	FRueObjectId MakeFrameId(const TCHAR* Text)
	{
		FRueObjectId Out;
		FRueObjectId::TryParse(Text, Out);
		return Out;
	}

	FRueFrameTransform MakeOffset(const FVector3d& OriginM, const FQuat4d& Rotation = FQuat4d::Identity)
	{
		FRueFrameTransform Transform;
		Transform.OriginInParentM = OriginM;
		Transform.RotationToParent = Rotation;
		return Transform;
	}
}

BEGIN_DEFINE_SPEC(FRueCoordinateSpec, "RUE.Astronomy.Coordinates", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueCoordinateSpec)

void FRueCoordinateSpec::Define()
{
	Describe(TEXT("Frame graph"), [this]()
	{
		It(TEXT("leaves a point unchanged in its own frame"), [this]()
		{
			FRueFrameGraph Graph;
			Graph.AddRootFrame(MakeFrameId(TEXT("root")));
			const FVector3d Point(1.0, -2.0, 3.0);
			FVector3d Out;
			TestTrue(TEXT("transform ok"), Graph.TransformPoint(MakeFrameId(TEXT("root")), MakeFrameId(TEXT("root")), Point, Out));
			TestTrue(ValueMessage(TEXT("identity"), Out, Point), Out == Point);
		});

		It(TEXT("applies translation and rotation (+90 deg about +Z) both ways"), [this]()
		{
			FRueFrameGraph Graph;
			Graph.AddRootFrame(MakeFrameId(TEXT("root")));
			const FQuat4d QuarterTurnZ(FVector3d(0.0, 0.0, 1.0), UE_DOUBLE_PI / 2.0);
			TestTrue(TEXT("add child"), Graph.AddFrame(MakeFrameId(TEXT("child")), MakeFrameId(TEXT("root")), MakeOffset(FVector3d(10.0, 0.0, 0.0), QuarterTurnZ)));

			FVector3d InRoot, BackInChild;
			Graph.TransformPoint(MakeFrameId(TEXT("child")), MakeFrameId(TEXT("root")), FVector3d(1.0, 0.0, 0.0), InRoot);
			TestTrue(ValueMessage(TEXT("child +X -> root"), InRoot, FVector3d(10.0, 1.0, 0.0)), VectorNearlyEqual(InRoot, FVector3d(10.0, 1.0, 0.0), 1.0e-12));
			Graph.TransformPoint(MakeFrameId(TEXT("root")), MakeFrameId(TEXT("child")), InRoot, BackInChild);
			TestTrue(ValueMessage(TEXT("root -> child"), BackInChild, FVector3d(1.0, 0.0, 0.0)), VectorNearlyEqual(BackInChild, FVector3d(1.0, 0.0, 0.0), 1.0e-12));
		});

		It(TEXT("round-trips between rotated sibling frames at planetary scale"), [this]()
		{
			FRueFrameGraph Graph;
			Graph.AddRootFrame(MakeFrameId(TEXT("sys")));
			Graph.AddFrame(MakeFrameId(TEXT("a")), MakeFrameId(TEXT("sys")), MakeOffset(FVector3d(1.0e11, 2.0e10, -3.0e9), FQuat4d(FVector3d(1.0, 0.0, 0.0), 0.5236)));
			Graph.AddFrame(MakeFrameId(TEXT("b")), MakeFrameId(TEXT("sys")), MakeOffset(FVector3d(-5.0e10, 7.0e10, 1.0e9), FQuat4d(FVector3d(1.0, 1.0, 1.0).GetSafeNormal(), 0.7854)));
			const FVector3d Point(1234.5, -6789.25, 42.0);
			FVector3d InB, BackInA;
			TestTrue(TEXT("a -> b"), Graph.TransformPoint(MakeFrameId(TEXT("a")), MakeFrameId(TEXT("b")), Point, InB));
			TestTrue(TEXT("b -> a"), Graph.TransformPoint(MakeFrameId(TEXT("b")), MakeFrameId(TEXT("a")), InB, BackInA));
			// Intermediate magnitudes ~1.6e11 m (ULP ~3e-5 m); 1 mm is a relative 6e-15.
			TestTrue(ValueMessage(TEXT("round trip within 1 mm"), BackInA, Point), VectorNearlyEqual(BackInA, Point, 1.0e-3));
		});

		It(TEXT("keeps meter detail under an interstellar offset by using the common ancestor"), [this]()
		{
			FRueFrameGraph Graph;
			Graph.AddRootFrame(MakeFrameId(TEXT("galaxy")));
			// Roughly the Sun's distance from the galactic centre (8 kpc).
			Graph.AddFrame(MakeFrameId(TEXT("sys")), MakeFrameId(TEXT("galaxy")), MakeOffset(FVector3d(2.5e20, 0.0, 0.0)));
			Graph.AddFrame(MakeFrameId(TEXT("planet")), MakeFrameId(TEXT("sys")), MakeOffset(FVector3d(1.496e11, 0.0, 0.0)));
			Graph.AddFrame(MakeFrameId(TEXT("planet-2")), MakeFrameId(TEXT("sys")), MakeOffset(FVector3d(2.279e11, 0.0, 0.0)));
			Graph.AddFrame(MakeFrameId(TEXT("surface")), MakeFrameId(TEXT("planet")), MakeOffset(FVector3d(6.371e6, 0.0, 0.0)));

			const FVector3d Point(1.0, 2.0, 3.0);
			FVector3d InPlanet, InSystem, InPlanet2;
			Graph.TransformPoint(MakeFrameId(TEXT("surface")), MakeFrameId(TEXT("planet")), Point, InPlanet);
			TestTrue(ValueMessage(TEXT("surface -> planet exact"), InPlanet, FVector3d(6371001.0, 2.0, 3.0)), VectorNearlyEqual(InPlanet, FVector3d(6371001.0, 2.0, 3.0), 1.0e-9));

			Graph.TransformPoint(MakeFrameId(TEXT("surface")), MakeFrameId(TEXT("sys")), Point, InSystem);
			const FVector3d ExpectedInSystem(1.496e11 + 6.371e6 + 1.0, 2.0, 3.0);
			TestTrue(ValueMessage(TEXT("surface -> system"), InSystem, ExpectedInSystem), VectorNearlyEqual(InSystem, ExpectedInSystem, 1.0e-4));

			Graph.TransformPoint(MakeFrameId(TEXT("surface")), MakeFrameId(TEXT("planet-2")), Point, InPlanet2);
			const FVector3d ExpectedInPlanet2(1.496e11 + 6.371e6 + 1.0 - 2.279e11, 2.0, 3.0);
			TestTrue(ValueMessage(TEXT("sibling planets via system, not galaxy"), InPlanet2, ExpectedInPlanet2), VectorNearlyEqual(InPlanet2, ExpectedInPlanet2, 1.0e-4));

			// Control: absolute galaxy coordinates cannot hold the 1 m detail (ULP at 2.5e20 m is 32768 m).
			const double Absolute = 2.5e20 + 1.0;
			TestTrue(TEXT("control: absolute coordinates lose the metre"), Absolute - 2.5e20 == 0.0);
		});

		It(TEXT("round-trips at interstellar distance within the double-precision bound"), [this]()
		{
			FRueFrameGraph Graph;
			Graph.AddRootFrame(MakeFrameId(TEXT("galaxy")));
			Graph.AddFrame(MakeFrameId(TEXT("sys-a")), MakeFrameId(TEXT("galaxy")), MakeOffset(FVector3d(0.0, 0.0, 0.0)));
			Graph.AddFrame(MakeFrameId(TEXT("sys-b")), MakeFrameId(TEXT("galaxy")), MakeOffset(FVector3d(4.0e16, 1.0e15, -2.0e14)));
			const FVector3d Point(1.0e11, 5.0e10, 0.0);
			FVector3d InA, BackInB;
			Graph.TransformPoint(MakeFrameId(TEXT("sys-b")), MakeFrameId(TEXT("sys-a")), Point, InA);
			Graph.TransformPoint(MakeFrameId(TEXT("sys-a")), MakeFrameId(TEXT("sys-b")), InA, BackInB);
			// ULP at 4e16 m is 8 m; the round trip may lose about one ULP.
			TestTrue(ValueMessage(TEXT("round trip within 16 m (relative 4e-16)"), BackInB, Point), VectorNearlyEqual(BackInB, Point, 16.0));
		});

		It(TEXT("rejects invalid frames and inputs"), [this]()
		{
			FRueFrameGraph Graph;
			FString Error;
			TestTrue(TEXT("root"), Graph.AddRootFrame(MakeFrameId(TEXT("root"))));
			TestFalse(TEXT("duplicate root"), Graph.AddRootFrame(MakeFrameId(TEXT("root")), &Error));
			TestFalse(TEXT("invalid ID"), Graph.AddRootFrame(FRueObjectId(), &Error));
			TestFalse(TEXT("unknown parent"), Graph.AddFrame(MakeFrameId(TEXT("x")), MakeFrameId(TEXT("nope")), MakeOffset(FVector3d::ZeroVector), &Error));
			TestFalse(TEXT("NaN origin"), Graph.AddFrame(MakeFrameId(TEXT("x")), MakeFrameId(TEXT("root")), MakeOffset(FVector3d(Rue::Tests::NaN(), 0.0, 0.0)), &Error));
			TestFalse(TEXT("non-unit rotation"), Graph.AddFrame(MakeFrameId(TEXT("x")), MakeFrameId(TEXT("root")), MakeOffset(FVector3d::ZeroVector, FQuat4d(0.0, 0.0, 0.0, 2.0)), &Error));
			TestFalse(TEXT("failed adds leave no frame"), Graph.HasFrame(MakeFrameId(TEXT("x"))));
			TestFalse(TEXT("root has no transform"), Graph.SetTransform(MakeFrameId(TEXT("root")), MakeOffset(FVector3d::ZeroVector), &Error));
			TestFalse(TEXT("unknown frame transform"), Graph.SetTransform(MakeFrameId(TEXT("nope")), MakeOffset(FVector3d::ZeroVector), &Error));

			Graph.AddRootFrame(MakeFrameId(TEXT("other-tree")));
			FVector3d Out;
			TestFalse(TEXT("disconnected trees"), Graph.TransformPoint(MakeFrameId(TEXT("root")), MakeFrameId(TEXT("other-tree")), FVector3d::ZeroVector, Out));
			TestFalse(TEXT("NaN point"), Graph.TransformPoint(MakeFrameId(TEXT("root")), MakeFrameId(TEXT("root")), FVector3d(0.0, Rue::Tests::NaN(), 0.0), Out));
		});

		It(TEXT("re-normalizes near-unit rotations so lengths are preserved"), [this]()
		{
			FRueFrameGraph Graph;
			Graph.AddRootFrame(MakeFrameId(TEXT("root")));
			const FQuat4d Exact(FVector3d(0.0, 0.0, 1.0), 1.0);
			const double Scale = 1.0 + 1.0e-8;
			const FQuat4d Sloppy(Exact.X * Scale, Exact.Y * Scale, Exact.Z * Scale, Exact.W * Scale);
			TestTrue(TEXT("accepted"), Graph.AddFrame(MakeFrameId(TEXT("r")), MakeFrameId(TEXT("root")), MakeOffset(FVector3d::ZeroVector, Sloppy)));
			FVector3d Out;
			Graph.TransformPoint(MakeFrameId(TEXT("r")), MakeFrameId(TEXT("root")), FVector3d(1.0e11, 0.0, 0.0), Out);
			TestTrue(ValueMessage(TEXT("length preserved within 1 mm at 1e11 m"), Out, FVector3d(1.0e11, 0.0, 0.0)), FMath::Abs(Out.Size() - 1.0e11) < 1.0e-3);
		});
	});

	Describe(TEXT("Render boundary"), [this]()
	{
		It(TEXT("maps right-handed meters to Unreal's left-handed centimeters"), [this]()
		{
			const FVector3d UU = Rue::Coordinates::DomainMetersToUnrealUnits(FVector3d(1.0, 2.0, 3.0));
			TestTrue(ValueMessage(TEXT("axes"), UU, FVector3d(100.0, -200.0, 300.0)), UU == FVector3d(100.0, -200.0, 300.0));
			TestTrue(TEXT("inverse"), Rue::Coordinates::UnrealUnitsToDomainMeters(UU) == FVector3d(1.0, 2.0, 3.0));
		});

		It(TEXT("produces camera-relative coordinates near a planet"), [this]()
		{
			FRueFrameGraph Graph;
			Graph.AddRootFrame(MakeFrameId(TEXT("sys")));
			Graph.AddFrame(MakeFrameId(TEXT("planet")), MakeFrameId(TEXT("sys")), MakeOffset(FVector3d(1.496e11, 0.0, 0.0)));
			Graph.AddFrame(MakeFrameId(TEXT("surface")), MakeFrameId(TEXT("planet")), MakeOffset(FVector3d(6.371e6, 0.0, 0.0)));

			// Camera 100 m above the surface point along +X.
			FRueRenderOrigin Origin;
			Origin.FrameId = MakeFrameId(TEXT("planet"));
			Origin.PositionInFrameM = FVector3d(6.371e6 + 100.0, 0.0, 0.0);

			FVector3d RenderUU;
			const ERueRenderConversionResult Result = Rue::Coordinates::ToRenderSpace(Graph, Origin, MakeFrameId(TEXT("surface")), FVector3d(0.0, 5.0, 0.0), RenderUU);
			TestTrue(TEXT("ok"), Result == ERueRenderConversionResult::Ok);
			const FVector3d Expected(-10000.0, -500.0, 0.0);
			TestTrue(ValueMessage(TEXT("camera-relative cm"), RenderUU, Expected), VectorNearlyEqual(RenderUU, Expected, 1.0e-6));
		});

		It(TEXT("reports far points, unknown frames and non-finite input instead of converting"), [this]()
		{
			FRueFrameGraph Graph;
			Graph.AddRootFrame(MakeFrameId(TEXT("sys")));
			Graph.AddFrame(MakeFrameId(TEXT("planet")), MakeFrameId(TEXT("sys")), MakeOffset(FVector3d(1.496e11, 0.0, 0.0)));
			FRueRenderOrigin Origin;
			Origin.FrameId = MakeFrameId(TEXT("planet"));

			FVector3d RenderUU(7.0, 7.0, 7.0);
			TestTrue(TEXT("4e16 m away is beyond render range"),
				Rue::Coordinates::ToRenderSpace(Graph, Origin, MakeFrameId(TEXT("sys")), FVector3d(4.0e16, 0.0, 0.0), RenderUU) == ERueRenderConversionResult::BeyondRenderRange);
			TestTrue(TEXT("unknown frame"),
				Rue::Coordinates::ToRenderSpace(Graph, Origin, MakeFrameId(TEXT("nope")), FVector3d::ZeroVector, RenderUU) == ERueRenderConversionResult::UnknownFrame);
			TestTrue(TEXT("non-finite"),
				Rue::Coordinates::ToRenderSpace(Graph, Origin, MakeFrameId(TEXT("sys")), FVector3d(Rue::Tests::Infinity(), 0.0, 0.0), RenderUU) == ERueRenderConversionResult::NonFinite);
			TestTrue(TEXT("output untouched on failure"), RenderUU == FVector3d(7.0, 7.0, 7.0));
		});
	});
}

#endif
