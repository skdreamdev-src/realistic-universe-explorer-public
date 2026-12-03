#pragma once

#include "CoreMinimal.h"
#include "Core/RueObjectId.h"
#include "Procedural/RueGenerationProfile.h"
#include "Procedural/RueStarSystemGenerator.h"

/** One sourced structural parameter of the galaxy profile (shown in the inspector). */
struct FRueGalaxyParameter
{
	FString Name;
	double Value = 0.0;
	FString Unit;
	FString Classification;
	FString Source;
};

/** One 0.25-dex luminosity bin of the local red-giant luminosity function (M11, derived from Hipparcos). */
struct FRueGiantLuminosityBin
{
	/** Bin k covers log10(L / Lsun) in [k * width, (k + 1) * width); used in star IDs ("g<k>"). */
	int32 Index = 0;
	double LogLuminosityMinSolar = 0.0;
	double LogLuminosityMaxSolar = 0.0;
	/** Red giants of the bin per cubic parsec at the Sun. */
	double DensityPerPc3 = 0.0;
	int32 Stars = 0;
	double LogTemperatureMeanK = 0.0;
	double LogTemperatureSigma = 0.0;
};

/** One row of the white-dwarf cooling sequence used by the model (Montreal 0.60 Msun hydrogen grid). */
struct FRueWhiteDwarfCoolingRow
{
	double AgeGyr = 0.0;
	double LogLuminositySolar = 0.0;
	double LogSurfaceGravityCgs = 0.0;
};

/**
 * Evolved-star populations of the galaxy profile (M11, "evolvedStars", optional): red giants and white
 * dwarfs added to the main-sequence systems with sourced local densities, plus the simple population
 * model that gives their masses, ages and the survival of their planets. Absent = main sequence only.
 */
struct FRueEvolvedStarsProfile
{
	double ImfSlope = 2.3;
	double DiskAgeGyr = 10.0;
	double SunMainSequenceLifetimeGyr = 10.0;
	double PostMainSequenceLifetimeFraction = 0.1;
	double MaxWhiteDwarfProgenitorMassSolar = 8.0;
	double InitialFinalMassSlope = 0.109;
	double InitialFinalMassInterceptSolar = 0.394;
	double ChandrasekharMassSolar = 1.44;
	double WhiteDwarfLocalDensityPerPc3 = 0.0;
	double GiantEngulfmentStellarRadii = 3.0;
	double WhiteDwarfClearedRadiusAu = 3.0;

	/** Mass of the cooling sequence (Msun) and its rows, in increasing age. */
	double CoolingMassSolar = 0.6;
	TArray<FRueWhiteDwarfCoolingRow> Cooling;
	/** Red-giant luminosity function, in increasing luminosity. */
	TArray<FRueGiantLuminosityBin> GiantBins;
	/** The model parameters with unit, classification and source, in file order. */
	TArray<FRueGalaxyParameter> Parameters;

	bool IsEnabled() const { return !GiantBins.IsEmpty() || (WhiteDwarfLocalDensityPerPc3 > 0.0 && Cooling.Num() >= 2); }
	double GiantLocalDensityPerPc3() const;
};

/**
 * Milky Way model ("rue.galaxy-profile", schema 1, Content/Data/Profiles): published structure
 * (Bland-Hawthorn & Gerhard 2016, GRAVITY 2019, Bennett & Bovy 2019, Reyle et al. 2021) plus an
 * illustrative spiral pattern and the rendering budget. Built by Tools/Data/build_deep_sky_catalog.py.
 */
struct FRueGalaxyProfile
{
	static constexpr int32 SupportedSchemaVersion = 1;

	FString ProfileId;
	int32 ProfileVersion = 1;
	FString Description;

	double CentreDistancePc = 0.0;
	double SunHeightPc = 0.0;
	double LocalSystemDensityPerPc3 = 0.0;
	double ThinDiskScaleLengthPc = 0.0;
	double ThinDiskScaleHeightPc = 0.0;
	double ThickDiskScaleLengthPc = 0.0;
	double ThickDiskScaleHeightPc = 0.0;
	double ThickDiskLocalDensityRatio = 0.0;
	double BulgeFraction = 0.0;
	double BarHalfLengthPc = 0.0;
	double BarAngleDeg = 0.0;
	double BarScaleHeightPc = 0.0;
	double DiskOuterRadiusPc = 0.0;

	int32 ArmCount = 4;
	double ArmPitchDeg = 12.0;
	double ArmAmplitude = 0.6;

	uint64 Seed = 1;
	double LimitingMagnitude = 7.0;
	double MaxGenerationRadiusPc = 1500.0;
	double MinCellEdgePc = 2.0;
	double ProximityRadiusPc = 5.0;
	double SunExclusionRadiusPc = 1.0;
	/**
	 * M8: procedural stars brighter than this apparent (bolometric) magnitude seen from the Sun are left
	 * out, because the real star catalog (Hipparcos, V < 6.5) is the naked-eye sky. 0 = keep all: the value
	 * to use when no real catalog is loaded, as nothing would stand in for them (star IDs are the same either way;
	 * Rue::Galaxy::ApplyRealSkyAvailability sets it).
	 */
	double RealSkyLimitingMagnitude = 0.0;
	int32 IntegratedLightParticles = 120000;

	/** The structural parameters with unit, classification and source, in file order. */
	TArray<FRueGalaxyParameter> Parameters;

	/** M11: red giants and white dwarfs (empty when the profile has no "evolvedStars" section). */
	FRueEvolvedStarsProfile Evolved;

	/** ID-safe key, e.g. "milkyway-v1". */
	FString Key() const;
};

/** Stellar population of a band: main sequence (M7) or the evolved stars added in M11. */
enum class ERueGalaxyPopulation : uint8
{
	MainSequence,
	Giant,
	WhiteDwarf
};

/** One luminosity band of the layered star population (brightness LOD). */
struct FRueGalaxyBand
{
	ERueGalaxyPopulation Population = ERueGalaxyPopulation::MainSequence;
	/**
	 * Main sequence and white dwarfs: the band covers luminosities [10^Exponent, 10^(Exponent+1)) Lsun.
	 * Giants: the index of the 0.25-dex luminosity-function bin (FRueGiantLuminosityBin::Index).
	 */
	int32 Exponent = 0;
	double LuminosityMinSolar = 0.0;
	double LuminosityMaxSolar = 0.0;
	/** Fraction of all star systems whose star falls in the band. */
	double Fraction = 0.0;
	/** Stars of this band are generated within this distance of the camera, in cubic cells of CellEdgePc. */
	double GenerationRadiusPc = 0.0;
	double CellEdgePc = 0.0;
	/** Per spectral class of the star profile: weight and mass range inside the band (weight 0 = absent). */
	TArray<double> ClassWeights;
	TArray<double> ClassMassMinSolar;
	TArray<double> ClassMassMaxSolar;
	/** Giants: index into FRueEvolvedStarsProfile::GiantBins. */
	int32 GiantBin = INDEX_NONE;
	/** White dwarfs: progenitor-mass cells (Msun) and their weights for stars of this band's luminosities. */
	TArray<double> ProgenitorWeights;
	TArray<double> ProgenitorMassMinSolar;
	TArray<double> ProgenitorMassMaxSolar;
};

struct FRueGalaxyCellKey
{
	int32 Band = 0;
	FIntVector Cell = FIntVector::ZeroValue;

	bool operator==(const FRueGalaxyCellKey& Other) const { return Band == Other.Band && Cell == Other.Cell; }
	friend uint32 GetTypeHash(const FRueGalaxyCellKey& Key)
	{
		return HashCombine(HashCombine(::GetTypeHash(Key.Band), ::GetTypeHash(Key.Cell.X)), HashCombine(::GetTypeHash(Key.Cell.Y), ::GetTypeHash(Key.Cell.Z)));
	}
};

/** One procedural star system of the galaxy (its star; planets are generated when visited). */
struct FRueGalaxyStar
{
	FRueObjectId Id;
	FString Name;
	FRueGalaxyCellKey Cell;
	int32 Index = 0;
	/** Galactocentric position (pc). */
	FVector3d PositionPc = FVector3d::ZeroVector;
	/** Seed of the system generated around the star (Rue::Procedural::GenerateSystemAroundStar). */
	uint64 SystemSeed = 0;
	Rue::Procedural::FRueGeneratedStar Star;
	int32 ClassIndex = INDEX_NONE;
	FColor Color = FColor::White;
};

/** A point sprite of a particle model: integrated light or deep-sky imagery (illustrative). */
struct FRueGalaxyParticle
{
	/** Offset from the model's anchor (pc, galactocentric axes for the galaxy, object axes for deep-sky models). */
	FVector3d PositionPc = FVector3d::ZeroVector;
	double LuminositySolar = 0.0;
	/** Physical radius (pc); 0 draws a point. */
	double RadiusPc = 0.0;
	FLinearColor Color = FLinearColor::White;
};

namespace Rue::Galaxy
{
	inline constexpr const TCHAR* ProfileSchemaName = TEXT("rue.galaxy-profile");
	inline constexpr const TCHAR* GeneratorName = TEXT("rue.galaxy");
	/** Bump on any change that alters generated stars for an existing profile (the determinism tests pin this). */
	inline constexpr const TCHAR* GeneratorVersion = TEXT("1.2.0"); // 1.1.0 (M8): real-sky replacement; 1.2.0 (M11): red giants and white dwarfs (main-sequence stars unchanged)
	inline constexpr const TCHAR* DefaultProfilePath = TEXT("Data/Profiles/rue.profile.galaxy.milkyway.json");
	/** Nominal solar bolometric absolute magnitude (IAU 2015 Resolution B2). */
	inline constexpr double SunBolometricMagnitude = 4.74;

	UNIVERSEEXPLORER_API bool ParseProfileJson(const FString& Text, FRueGalaxyProfile& OutProfile, TArray<FString>& OutErrors);
	UNIVERSEEXPLORER_API bool LoadProfileFile(const FString& Path, FRueGalaxyProfile& OutProfile, TArray<FString>& OutErrors);

	/** Distance (pc) at which a star of LuminositySolar reaches apparent bolometric magnitude LimitingMagnitude (no extinction). */
	UNIVERSEEXPLORER_API double VisibilityDistancePc(double LuminositySolar, double LimitingMagnitude);

	/** "main sequence", "red giants", "white dwarfs". */
	UNIVERSEEXPLORER_API const TCHAR* PopulationName(ERueGalaxyPopulation Population);
	/** Letter of the population in star IDs: 'b' (main-sequence band), 'g' (giant bin), 'w' (white-dwarf band). */
	UNIVERSEEXPLORER_API TCHAR PopulationIdLetter(ERueGalaxyPopulation Population);

	/**
	 * ADR-027: the procedural stars that would be naked-eye from the Sun are left out only while a real star catalog
	 * draws that sky. Without one (missing, rejected or not configured) this sets the profile's RealSkyLimitingMagnitude
	 * to 0, so they stay drawn, listed and visitable under the IDs they always have. Call it before
	 * FRueGalaxyModel::Initialize. True when it turned the replacement off (worth a warning), false when it left the
	 * profile as it was (a real catalog is loaded, or the profile replaces nothing).
	 */
	UNIVERSEEXPLORER_API bool ApplyRealSkyAvailability(FRueGalaxyProfile& Profile, bool bRealCatalogLoaded);
}

/**
 * Procedural Milky Way (M7, ADR-025). Pure, deterministic, thread-safe const queries.
 *
 * Density: thin and thick exponential discs (truncated at DiskOuterRadiusPc) normalised to the
 * sourced local density of star systems at the Sun, the thin disc modulated by an illustrative
 * logarithmic spiral, and an exponential bar/bulge holding BulgeFraction of all systems.
 *
 * Layered population (brightness LOD, after the visibility of stars): stars are split into
 * luminosity decades; a band's stars are generated only in cubic cells within the distance at which
 * they are brighter than the limiting magnitude (bounded below by the proximity radius and above by
 * the maximum generation radius). Each cell is an independent stream keyed by (band, cell), so any
 * star can be regenerated from its ID. The rest of the galaxy is integrated light.
 */
class UNIVERSEEXPLORER_API FRueGalaxyModel
{
public:
	/** Maximum stars generated in one cell; denser cells keep a deterministic subset (the integrated light shows the rest). */
	static constexpr int32 MaxStarsPerCell = 2048;

	bool Initialize(const FRueGalaxyProfile& InGalaxy, const FRueGenerationProfile& InStars, const FVector3d& InSunPositionPc, FString* OutError = nullptr);
	bool IsValid() const { return bValid; }

	const FRueGalaxyProfile& GetProfile() const { return Galaxy; }
	const FRueGenerationProfile& GetStarProfile() const { return Stars; }
	FVector3d GetSunPositionPc() const { return SunPositionPc; }

	// --- Density (star systems per cubic parsec, galactocentric pc) ---
	double ThinDiskDensity(const FVector3d& PositionPc) const;
	double ThickDiskDensity(const FVector3d& PositionPc) const;
	double BulgeDensity(const FVector3d& PositionPc) const;
	double DensityPerPc3(const FVector3d& PositionPc) const;
	/**
	 * An upper bound of DensityPerPc3 anywhere within RadiusPc of PositionPc: each component at the smallest distances
	 * the sphere allows and the spiral modulation at its crest. RandomStarNear skips the space it proves empty.
	 */
	double DensityBoundPerPc3(const FVector3d& PositionPc, double RadiusPc) const;
	/** Spiral modulation of the thin disc (azimuthal mean 1, equal to 1 at the Sun). */
	double ArmFactor(double CylindricalRadiusPc, double AzimuthRad) const;
	double GetThinDiskSystems() const { return ThinSystems; }
	double GetThickDiskSystems() const { return ThickSystems; }
	double GetBulgeSystems() const { return BulgeSystems; }
	double GetTotalSystems() const { return ThinSystems + ThickSystems + BulgeSystems; }
	/** Mean main-sequence luminosity per system from the star profile (Lsun); the integrated light uses it. */
	double GetMeanLuminositySolar() const { return MeanLuminositySolar; }
	/** Sum of the band fractions of a population (stars of that population per main-sequence system). */
	double GetPopulationFraction(ERueGalaxyPopulation Population) const;

	// --- Layered star population ---
	/** Main-sequence bands first (indices as in generator 1.1.0), then giant bins, then white-dwarf bands. */
	const TArray<FRueGalaxyBand>& GetBands() const { return Bands; }
	/** Short unique band label, e.g. "b2", "g6", "wn3" (the band part of its stars' IDs). */
	FString BandKey(int32 Band) const;
	/** Cells of a band within its generation radius of the camera. */
	void CellsAround(int32 Band, const FVector3d& CameraPc, TArray<FIntVector>& OutCells) const;
	/** Expected number of systems of the band in the cell (before the per-cell cap). */
	double ExpectedStars(const FRueGalaxyCellKey& Key) const;
	/**
	 * The cell's stars, in generation order (deterministic; stars inside the Sun exclusion zone are
	 * omitted). bWithIdentity = false skips the ID and name strings (renderer fast path).
	 */
	void GenerateCell(const FRueGalaxyCellKey& Key, TArray<FRueGalaxyStar>& OutStars, bool bWithIdentity = true) const;
	/**
	 * Every generated star within RadiusPc of CenterPc, nearest first (stars replaced by the real sky excluded). The cost
	 * grows with the cells in the sphere (about 14,000 at 15 pc but 410,000, some 0.1-0.2 s, at 50 pc) and with the stars
	 * of the cells (millions near the Galactic centre), so use RandomStarNear to pick one.
	 */
	void StarsNear(const FVector3d& CenterPc, double RadiusPc, TArray<FRueGalaxyStar>& OutStars) const;
	/**
	 * A random star that StarsNear(CenterPc, RadiusPc) would list, other than ExcludeId; deterministic for Seed; false
	 * when there is none. Where a small probe sphere (a dozen stars expected at the centre's density, 0.5 to 8 pc, at most
	 * a quarter of RadiusPc) holds at least 4, it lists such probes around random points and picks one of their stars,
	 * probing again (up to 24 times, which all miss with a chance below 1e-7, giving false) when that star lies outside
	 * RadiusPc or is ExcludeId: every star is about equally likely (one in a dense clump a little less) and the work stays
	 * bounded at any density (a probe takes a few ms near the Sun, a few tens of ms near the Galactic centre, where it
	 * regenerates cells capped at 2,048 stars). Where stars are sparser (a few kiloparsecs above the disc, near its edge)
	 * it lists the whole sphere and picks uniformly, so it misses none: at 50 pc that costs about 0.1-0.2 s, its cells.
	 * Space that DensityBoundPerPc3 proves empty (the cells around the sphere could hold under 1e-6 stars, e.g. at the
	 * galaxy map's viewpoint) returns false at once.
	 */
	bool RandomStarNear(const FVector3d& CenterPc, double RadiusPc, uint64 Seed, FRueGalaxyStar& OutStar, const FRueObjectId& ExcludeId = FRueObjectId()) const;
	/**
	 * True when the star would be brighter than RealSkyLimitingMagnitude seen from the Sun: the real
	 * star catalog replaces it, so it is not drawn, listed or visitable (GenerateCell still returns it,
	 * so indices and every other ID stay stable).
	 */
	bool IsReplacedByRealSky(const FRueGalaxyStar& Star) const;

	/**
	 * "proc.<key>.<p><exponent>.c<x>_<y>_<z>.k<index>" with p = b (main sequence), g (giant bin) or w (white
	 * dwarfs); negative numbers are written "n<value>".
	 */
	FRueObjectId MakeStarId(const FRueGalaxyCellKey& Key, int32 Index) const;
	bool TryParseStarId(const FRueObjectId& Id, FRueGalaxyCellKey& OutKey, int32& OutIndex) const;
	/** Regenerates the star an ID names; false if the ID is malformed or names no generated star. */
	bool FindStar(const FRueObjectId& Id, FRueGalaxyStar& OutStar) const;
	/** "proc.<key>": every star ID and every visited system ID starts with it. */
	FString GetIdPrefix() const;

	/** The system generated around a galaxy star (its dataset ID is the star ID). */
	Rue::Procedural::FRueGeneratedSystem GenerateSystemFor(const FRueGalaxyStar& Star) const;

	// --- Integrated light (whole galaxy) ---
	/** IntegratedLightParticles samples of the density, each carrying an equal share of the total luminosity. */
	void GenerateIntegratedLight(TArray<FRueGalaxyParticle>& OutParticles) const;

private:
	uint64 CellHash(const FRueGalaxyCellKey& Key) const;
	void AddEvolvedBands();
	void FinishBand(FRueGalaxyBand& Band) const;
	FVector3d SampleInCell(const FRueGalaxyCellKey& Key, class FRueRandom& Random, double DensityBound) const;
	double CellDensityBound(const FRueGalaxyCellKey& Key) const;

	FRueGalaxyProfile Galaxy;
	FRueGenerationProfile Stars;
	FVector3d SunPositionPc = FVector3d::ZeroVector;
	TArray<FRueGalaxyBand> Bands;

	double ThinNorm = 0.0;
	double ThickNorm = 0.0;
	double BulgeNorm = 0.0;
	double BarA = 0.0, BarB = 0.0, BarC = 0.0;
	FVector3d BarAxis = FVector3d(1.0, 0.0, 0.0);
	FVector3d BarSide = FVector3d(0.0, 1.0, 0.0);
	double ArmReferenceRadiusPc = 1.0;
	double ArmPhaseRad = 0.0;
	double ThinSystems = 0.0, ThickSystems = 0.0, BulgeSystems = 0.0;
	double MeanLuminositySolar = 0.0;
	/** Giant progenitor masses (M11): cells and weights. */
	TArray<double> GiantMassWeights;
	TArray<double> GiantMassMinSolar;
	TArray<double> GiantMassMaxSolar;
	bool bValid = false;
};
