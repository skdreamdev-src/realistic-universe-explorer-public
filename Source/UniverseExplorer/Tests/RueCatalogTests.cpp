#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Catalog/RueCatalog.h"
#include "Catalog/RueCatalogParser.h"
#include "Misc/Paths.h"

namespace
{
	/** One object; Parent == nullptr writes JSON null. Extra is appended inside the object (start with a comma). */
	FString MakeObj(const TCHAR* Id, const TCHAR* Parent, const TCHAR* Extra = TEXT(""), const TCHAR* Type = TEXT("planet"))
	{
		const FString ParentJson = Parent ? FString::Printf(TEXT("\"%s\""), Parent) : FString(TEXT("null"));
		return FString::Printf(TEXT("{\"id\": \"%s\", \"name\": \"Name %s\", \"objectType\": \"%s\", \"parentId\": %s, \"classification\": \"fictional\"%s}"),
			Id, Id, Type, *ParentJson, Extra);
	}

	FString MakeDataset(const FString& Objects, const TCHAR* SchemaVersion = TEXT("1"), const TCHAR* DatasetId = TEXT("test.dataset"))
	{
		return FString::Printf(TEXT("{\"schemaVersion\": %s, \"datasetId\": \"%s\", \"classification\": \"fictional\", \"objects\": [%s]}"),
			SchemaVersion, DatasetId, *Objects);
	}

	FString JoinJson(std::initializer_list<FString> Parts)
	{
		return FString::Join(TArray<FString>(Parts), TEXT(", "));
	}

	FRueCatalogParseResult ParseJson(const FString& Json)
	{
		return Rue::Catalog::ParseDatasetJson(Json, TEXT("test"));
	}

	bool HasDiagnostic(const FRueCatalogParseResult& Result, ERueDiagnosticSeverity Severity, const TCHAR* Path)
	{
		for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
		{
			if (Diagnostic.Severity == Severity && Diagnostic.JsonPath == Path)
			{
				return true;
			}
		}
		return false;
	}

	FString DumpDiagnostics(const FRueCatalogParseResult& Result)
	{
		TArray<FString> Lines;
		for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
		{
			Lines.Add(Diagnostic.ToString());
		}
		return Lines.IsEmpty() ? FString(TEXT("(no diagnostics)")) : FString::Join(Lines, TEXT(" | "));
	}

	FRueObjectId MakeId(const TCHAR* Text)
	{
		FRueObjectId Out;
		FRueObjectId::TryParse(Text, Out);
		return Out;
	}

	const FString StarAndPlanet = JoinJson({
		MakeObj(TEXT("star-a"), nullptr, TEXT(", \"massKg\": 2.0e30"), TEXT("star")),
		MakeObj(TEXT("planet-b"), TEXT("star-a"), TEXT(", \"semiMajorAxisM\": 1.5e11, \"eccentricity\": 0.01")) });
}

BEGIN_DEFINE_SPEC(FRueCatalogSpec, "RUE.Catalog", RUE_UNIT_TEST_FLAGS)
	void ExpectError(const FString& Json, const TCHAR* Path)
	{
		const FRueCatalogParseResult Result = ParseJson(Json);
		TestTrue(FString::Printf(TEXT("error at %s; got: %s"), Path, *DumpDiagnostics(Result)), HasDiagnostic(Result, ERueDiagnosticSeverity::Error, Path));
		TestFalse(TEXT("no dataset returned when there are errors"), Result.Dataset.IsSet());
	}
END_DEFINE_SPEC(FRueCatalogSpec)

void FRueCatalogSpec::Define()
{
	Describe(TEXT("Parser: valid data"), [this]()
	{
		It(TEXT("parses a minimal dataset and keeps unknown values unknown"), [this]()
		{
			const FRueCatalogParseResult Result = ParseJson(MakeDataset(StarAndPlanet));
			TestTrue(DumpDiagnostics(Result), Result.Diagnostics.IsEmpty());
			if (!TestTrue(TEXT("dataset returned"), Result.Dataset.IsSet()))
			{
				return;
			}
			const FRueCatalogDataset& Data = *Result.Dataset;
			TestEqual(TEXT("schema version"), Data.SchemaVersion, 1);
			TestEqual(TEXT("object count"), Data.Objects.Num(), 2);
			const FRueCelestialBodyRecord& Star = Data.Objects[0];
			const FRueCelestialBodyRecord& Planet = Data.Objects[1];
			TestTrue(TEXT("star is root"), !Star.ParentId.IsSet());
			TestTrue(TEXT("star mass"), Star.MassKg.IsSet() && *Star.MassKg == 2.0e30);
			TestFalse(TEXT("planet mass unknown, not zero"), Planet.MassKg.IsSet());
			TestFalse(TEXT("planet radius unknown"), Planet.MeanRadiusM.IsSet());
			TestTrue(TEXT("planet parent"), Planet.ParentId.IsSet() && *Planet.ParentId == MakeId(TEXT("star-a")));
			TestTrue(TEXT("type"), Planet.ObjectType == ERueObjectType::Planet);
			TestTrue(TEXT("classification"), Planet.Classification == ERueClassification::Fictional);
		});

		It(TEXT("treats explicit null numbers as unknown"), [this]()
		{
			const FRueCatalogParseResult Result = ParseJson(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"massKg\": null"), TEXT("star"))));
			TestTrue(DumpDiagnostics(Result), Result.Dataset.IsSet() && !Result.Dataset->Objects[0].MassKg.IsSet());
		});

		It(TEXT("accepts a circular orbit (e = 0)"), [this]()
		{
			const FRueCatalogParseResult Result = ParseJson(MakeDataset(JoinJson({ MakeObj(TEXT("s"), nullptr, TEXT(""), TEXT("star")), MakeObj(TEXT("p"), TEXT("s"), TEXT(", \"eccentricity\": 0")) })));
			TestTrue(DumpDiagnostics(Result), Result.Dataset.IsSet());
		});

		It(TEXT("warns about unrecognized fields but still returns the dataset"), [this]()
		{
			const FRueCatalogParseResult Result = ParseJson(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"masKg\": 5"), TEXT("star"))));
			TestTrue(DumpDiagnostics(Result), HasDiagnostic(Result, ERueDiagnosticSeverity::Warning, TEXT("$.objects[0].masKg")));
			TestTrue(TEXT("dataset returned"), Result.Dataset.IsSet());
			TestEqual(TEXT("no errors"), Result.NumErrors(), 0);
		});
	});

	Describe(TEXT("Parser: schema versioning"), [this]()
	{
		It(TEXT("requires schemaVersion"), [this]()
		{
			ExpectError(TEXT("{\"datasetId\": \"x\", \"classification\": \"fictional\", \"objects\": []}"), TEXT("$.schemaVersion"));
		});
		It(TEXT("rejects unsupported future versions"), [this]()
		{
			ExpectError(MakeDataset(StarAndPlanet, TEXT("3")), TEXT("$.schemaVersion"));
		});
		It(TEXT("rejects non-integer and zero versions"), [this]()
		{
			ExpectError(MakeDataset(StarAndPlanet, TEXT("1.5")), TEXT("$.schemaVersion"));
			ExpectError(MakeDataset(StarAndPlanet, TEXT("0")), TEXT("$.schemaVersion"));
			ExpectError(MakeDataset(StarAndPlanet, TEXT("\"1\"")), TEXT("$.schemaVersion"));
		});
		It(TEXT("rejects invalid JSON"), [this]()
		{
			ExpectError(TEXT("{ \"schemaVersion\": 1, "), TEXT("$"));
		});
	});

	Describe(TEXT("Parser: identity and hierarchy"), [this]()
	{
		It(TEXT("rejects duplicate IDs"), [this]()
		{
			ExpectError(MakeDataset(JoinJson({ MakeObj(TEXT("a"), nullptr, TEXT(""), TEXT("star")), MakeObj(TEXT("a"), nullptr, TEXT(""), TEXT("star")) })), TEXT("$.objects[1].id"));
		});
		It(TEXT("rejects non-canonical IDs"), [this]()
		{
			ExpectError(MakeDataset(MakeObj(TEXT("Earth"), nullptr)), TEXT("$.objects[0].id"));
			ExpectError(MakeDataset(StarAndPlanet, TEXT("1"), TEXT("Bad Id")), TEXT("$.datasetId"));
		});
		It(TEXT("requires the parentId key (null for roots)"), [this]()
		{
			ExpectError(MakeDataset(TEXT("{\"id\": \"a\", \"name\": \"A\", \"objectType\": \"star\", \"classification\": \"fictional\"}")), TEXT("$.objects[0].parentId"));
		});
		It(TEXT("rejects unknown parents, self-parents and cycles"), [this]()
		{
			ExpectError(MakeDataset(MakeObj(TEXT("a"), TEXT("missing"))), TEXT("$.objects[0].parentId"));
			ExpectError(MakeDataset(MakeObj(TEXT("a"), TEXT("a"))), TEXT("$.objects[0].parentId"));
			ExpectError(MakeDataset(JoinJson({ MakeObj(TEXT("a"), TEXT("b")), MakeObj(TEXT("b"), TEXT("a")) })), TEXT("$.objects[0].parentId"));
		});
		It(TEXT("rejects orbit fields on a root object"), [this]()
		{
			ExpectError(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"semiMajorAxisM\": 1.0e11"), TEXT("star"))), TEXT("$.objects[0]"));
		});
		It(TEXT("rejects unknown enum values and empty names"), [this]()
		{
			ExpectError(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(""), TEXT("blackhole"))), TEXT("$.objects[0].objectType"));
			ExpectError(MakeDataset(TEXT("{\"id\": \"a\", \"name\": \"  \", \"objectType\": \"star\", \"parentId\": null, \"classification\": \"fictional\"}")), TEXT("$.objects[0].name"));
			ExpectError(MakeDataset(TEXT("{\"id\": \"a\", \"name\": \"A\", \"objectType\": \"star\", \"parentId\": null, \"classification\": \"real\"}")), TEXT("$.objects[0].classification"));
		});
	});

	Describe(TEXT("Parser: numeric validation"), [this]()
	{
		It(TEXT("rejects physically impossible values without clamping"), [this]()
		{
			ExpectError(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"massKg\": -1"), TEXT("star"))), TEXT("$.objects[0].massKg"));
			ExpectError(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"meanRadiusM\": 0"), TEXT("star"))), TEXT("$.objects[0].meanRadiusM"));
			ExpectError(MakeDataset(JoinJson({ MakeObj(TEXT("s"), nullptr, TEXT(""), TEXT("star")), MakeObj(TEXT("p"), TEXT("s"), TEXT(", \"eccentricity\": 1.0")) })), TEXT("$.objects[1].eccentricity"));
			ExpectError(MakeDataset(JoinJson({ MakeObj(TEXT("s"), nullptr, TEXT(""), TEXT("star")), MakeObj(TEXT("p"), TEXT("s"), TEXT(", \"eccentricity\": -0.1")) })), TEXT("$.objects[1].eccentricity"));
			ExpectError(MakeDataset(JoinJson({ MakeObj(TEXT("s"), nullptr, TEXT(""), TEXT("star")), MakeObj(TEXT("p"), TEXT("s"), TEXT(", \"orbitalPeriodS\": -3")) })), TEXT("$.objects[1].orbitalPeriodS"));
		});
		It(TEXT("rejects non-finite numbers (UE's JSON reader accepts NaN/Infinity literals)"), [this]()
		{
			ExpectError(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"massKg\": NaN"), TEXT("star"))), TEXT("$.objects[0].massKg"));
			ExpectError(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"massKg\": Inf"), TEXT("star"))), TEXT("$.objects[0].massKg"));
			ExpectError(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"massKg\": 1e999"), TEXT("star"))), TEXT("$.objects[0].massKg"));
		});
		It(TEXT("rejects wrongly typed values"), [this]()
		{
			ExpectError(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"massKg\": \"heavy\""), TEXT("star"))), TEXT("$.objects[0].massKg"));
			ExpectError(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"tags\": \"rocky\""), TEXT("star"))), TEXT("$.objects[0].tags"));
			ExpectError(MakeDataset(MakeObj(TEXT("a"), nullptr, TEXT(", \"dataVersion\": 1.5"), TEXT("star"))), TEXT("$.objects[0].dataVersion"));
		});
	});

	Describe(TEXT("Catalog"), [this]()
	{
		It(TEXT("indexes objects by stable ID and finds names and children"), [this]()
		{
			FRueCatalog Catalog;
			TArray<FRueCatalogDiagnostic> Diagnostics;
			FRueCatalogParseResult Result = ParseJson(MakeDataset(StarAndPlanet));
			TestTrue(TEXT("added"), Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Diagnostics));
			TestEqual(TEXT("objects"), Catalog.NumObjects(), 2);
			const FRueCelestialBodyRecord* Planet = Catalog.FindById(MakeId(TEXT("planet-b")));
			TestTrue(TEXT("found by ID"), Planet && Planet->Name == TEXT("Name planet-b"));
			TestEqual(TEXT("name match ignores case"), Catalog.FindByName(TEXT("NAME PLANET-B")).Num(), 1);
			TestEqual(TEXT("children of star"), Catalog.GetChildren(MakeId(TEXT("star-a"))).Num(), 1);
			TestTrue(TEXT("unknown ID"), Catalog.FindById(MakeId(TEXT("nope"))) == nullptr);
			TestTrue(TEXT("dataset lookup"), Catalog.FindDatasetContaining(MakeId(TEXT("planet-b"))) != nullptr);
		});

		It(TEXT("rejects colliding datasets atomically"), [this]()
		{
			FRueCatalog Catalog;
			TArray<FRueCatalogDiagnostic> Diagnostics;
			FRueCatalogParseResult First = ParseJson(MakeDataset(StarAndPlanet, TEXT("1"), TEXT("set.one")));
			Catalog.AddDataset(MoveTemp(First.Dataset.GetValue()), Diagnostics);
			const FRueCelestialBodyRecord* StablePointer = Catalog.FindById(MakeId(TEXT("star-a")));

			// New object "c" plus a colliding "star-a": nothing may be added.
			FRueCatalogParseResult Second = ParseJson(MakeDataset(JoinJson({ MakeObj(TEXT("c"), nullptr, TEXT(""), TEXT("star")), MakeObj(TEXT("star-a"), nullptr, TEXT(""), TEXT("star")) }), TEXT("1"), TEXT("set.two")));
			TestFalse(TEXT("collision rejected"), Catalog.AddDataset(MoveTemp(Second.Dataset.GetValue()), Diagnostics));
			TestEqual(TEXT("nothing added"), Catalog.NumObjects(), 2);
			TestTrue(TEXT("c not added"), Catalog.FindById(MakeId(TEXT("c"))) == nullptr);
			TestFalse(TEXT("collision reported"), Diagnostics.IsEmpty());

			// Same dataset ID again.
			FRueCatalogParseResult Third = ParseJson(MakeDataset(MakeObj(TEXT("d"), nullptr, TEXT(""), TEXT("star")), TEXT("1"), TEXT("set.one")));
			TestFalse(TEXT("dataset ID reuse rejected"), Catalog.AddDataset(MoveTemp(Third.Dataset.GetValue()), Diagnostics));

			// A non-colliding dataset is added and earlier pointers stay valid.
			FRueCatalogParseResult Fourth = ParseJson(MakeDataset(MakeObj(TEXT("e"), nullptr, TEXT(""), TEXT("star")), TEXT("1"), TEXT("set.four")));
			TestTrue(TEXT("independent dataset added"), Catalog.AddDataset(MoveTemp(Fourth.Dataset.GetValue()), Diagnostics));
			TestTrue(TEXT("pointer stable across adds"), Catalog.FindById(MakeId(TEXT("star-a"))) == StablePointer);
		});
	});

	Describe(TEXT("Sample solar-system fixture"), [this]()
	{
		It(TEXT("loads Content/Data/Catalogs/sample_solar_system.json without errors or warnings"), [this]()
		{
			const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data/Catalogs/sample_solar_system.json"));
			const FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(Path);
			TestTrue(FString::Printf(TEXT("%s: %s"), *Path, *DumpDiagnostics(Result)), Result.Diagnostics.IsEmpty());
			if (!TestTrue(TEXT("dataset returned"), Result.Dataset.IsSet()))
			{
				return;
			}
			const FRueCatalogDataset& Data = *Result.Dataset;
			TestEqual(TEXT("dataset id"), Data.DatasetId.ToString(), FString(TEXT("rue.sample.solar-system")));
			TestTrue(TEXT("labelled approximate"), Data.Classification == ERueClassification::Approximate);
			TestEqual(TEXT("Sun + 8 planets"), Data.Objects.Num(), 9);

			FRueCatalog Catalog;
			TArray<FRueCatalogDiagnostic> Diagnostics;
			FRueCatalogDataset Copy = Data;
			TestTrue(TEXT("catalog accepts fixture"), Catalog.AddDataset(MoveTemp(Copy), Diagnostics));
			TestEqual(TEXT("8 planets orbit sol"), Catalog.GetChildren(MakeId(TEXT("sol"))).Num(), 8);

			const FRueCelestialBodyRecord* Sun = Catalog.FindById(MakeId(TEXT("sol")));
			const FRueCelestialBodyRecord* Earth = Catalog.FindById(MakeId(TEXT("earth")));
			const FRueCelestialBodyRecord* Mercury = Catalog.FindById(MakeId(TEXT("mercury")));
			if (!TestTrue(TEXT("sol, earth, mercury present"), Sun && Earth && Mercury))
			{
				return;
			}
			TestTrue(TEXT("sun is root"), !Sun->ParentId.IsSet());
			TestFalse(TEXT("sun has no orbit (unknown, not zero)"), Sun->SemiMajorAxisM.IsSet());
			TestTrue(TEXT("earth e"), Earth->Eccentricity.IsSet() && *Earth->Eccentricity == 0.0167);
			TestTrue(TEXT("earth a"), Earth->SemiMajorAxisM.IsSet() && *Earth->SemiMajorAxisM == 149600000000.0);
			TestFalse(TEXT("mercury mass absent in fixture -> unknown"), Mercury->MassKg.IsSet());
		});
	});
}

#endif
