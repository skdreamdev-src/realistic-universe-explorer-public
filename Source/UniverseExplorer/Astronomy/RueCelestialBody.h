#pragma once

#include "CoreMinimal.h"
#include "Core/RueObjectId.h"
#include "Astronomy/RueCelestialTypes.h"

/**
 * Provenance record (SCIENTIFIC_DATA_POLICY.md, DATA_DICTIONARY.md).
 * An empty string means "not provided". It never means "none applies".
 */
struct FRueProvenance
{
	FString SourceName;
	FString SourceIdentifier;
	FString SourceUrl;
	FString RetrievalDate;
	FString License;
	FString OriginalUnit;
	FString ReferenceFrame;
	FString ReferenceEpoch;
	FString TransformationNotes;
	FString Uncertainty;
};

/** A block of values that carries its own classification and provenance (schema v2). */
template <typename T>
struct TRueSourced
{
	T Value;
	ERueClassification Classification = ERueClassification::Approximate;
	TOptional<FRueProvenance> Source;
};

/**
 * Keplerian elements relative to the parent body, in the mean ecliptic and equinox of J2000
 * (schema v2 "orbit"). Elements vary linearly with time through the optional rates; outside the
 * validity span the a, e and i rates are held at its edges (Rue::Orbit::ElementsAt).
 * The mean motion is explicit when the source provides it, otherwise it is derived from the
 * parent's gravitational parameter (two-body).
 */
struct FRueOrbitalElements
{
	FString Model;
	FString ReferenceFrame;
	double EpochSecondsSinceJ2000 = 0.0;
	double SemiMajorAxisM = 0.0;
	double Eccentricity = 0.0;
	double InclinationRad = 0.0;
	double LongitudeOfAscendingNodeRad = 0.0;
	double ArgumentOfPeriapsisRad = 0.0;
	double MeanAnomalyAtEpochRad = 0.0;
	TOptional<double> MeanMotionRadPerS;

	double SemiMajorAxisRateMPerS = 0.0;
	double EccentricityRatePerS = 0.0;
	double InclinationRateRadPerS = 0.0;
	double LongitudeOfAscendingNodeRateRadPerS = 0.0;
	double ArgumentOfPeriapsisRateRadPerS = 0.0;

	/** Time span over which the source states the elements are valid; unset = unbounded. */
	TOptional<double> ValidFromSecondsSinceJ2000;
	TOptional<double> ValidToSecondsSinceJ2000;
};

/**
 * One IAU periodic (nutation/precession) term with phase theta(t) = Phase + Rate*dt + Quadratic*dt^2:
 * RA += RaAmplitude * sin(theta), Dec += DecAmplitude * cos(theta), W += PmAmplitude * sin(theta).
 */
struct FRueRotationPeriodicTerm
{
	double PhaseRad = 0.0;
	double PhaseRateRadPerS = 0.0;
	double PhaseQuadraticRadPerS2 = 0.0;
	double RaAmplitudeRad = 0.0;
	double DecAmplitudeRad = 0.0;
	double PmAmplitudeRad = 0.0;
};

/**
 * IAU WGCCRE rotation model (schema v2 "rotation"), relative to the ICRF: pole right ascension and
 * declination and prime-meridian angle W, each linear in time plus optional periodic terms.
 * Outside the optional validity span the linear pole terms are held at its edges (W and the periodic
 * terms keep running; Rue::Rotation).
 */
struct FRueRotationElements
{
	TArray<FRueRotationPeriodicTerm> PeriodicTerms;
	FString Model;
	FString ReferenceFrame;
	double EpochSecondsSinceJ2000 = 0.0;
	double PoleRightAscensionRad = 0.0;
	double PoleRightAscensionRateRadPerS = 0.0;
	double PoleDeclinationRad = UE_DOUBLE_HALF_PI;
	double PoleDeclinationRateRadPerS = 0.0;
	double PrimeMeridianRad = 0.0;
	double RotationRateRadPerS = 0.0;

	/** Time span over which the linear pole terms are taken as valid (optional schema v2 keys, as for orbits); unset = unbounded. */
	TOptional<double> ValidFromSecondsSinceJ2000;
	TOptional<double> ValidToSecondsSinceJ2000;
};

struct FRueRingBand
{
	FString Name;
	double InnerRadiusM = 0.0;
	double OuterRadiusM = 0.0;
};

/** Ring system in the body's equatorial plane. */
struct FRueRingSystem
{
	double InnerRadiusM = 0.0;
	double OuterRadiusM = 0.0;
	TArray<FRueRingBand> Bands;
};

struct FRueRadii
{
	double EquatorialAM = 0.0;
	double EquatorialBM = 0.0;
	double PolarM = 0.0;
};

/** Illustrative rendering hints. Always classified "fictional"; never scientific data. */
enum class ERuePresentationStyle : uint8
{
	Rocky,
	EarthLike,
	Cloudy,
	GasGiant,
	IceGiant,
	Star
};

struct FRuePresentation
{
	ERuePresentationStyle Style = ERuePresentationStyle::Rocky;
	FColor Color = FColor(128, 128, 128);
	FColor SecondaryColor = FColor(90, 90, 90);
	TOptional<FColor> AtmosphereColor;
	double AtmosphereStrength = 0.0;
};

/**
 * Position on the sky (schema v2 "astrometry", M7): objects outside the loaded star system (named stars,
 * galaxies, nebulae, clusters). ICRS right ascension and declination plus a distance, at J2000 or, for a
 * record with a proper motion, at PositionEpochSecondsSinceJ2000 (J1991.25 for the Hipparcos named stars).
 * Records with a proper motion (M10: the named stars) are placed at the simulation date by
 * Rue::Galactic::AstrometryIcrsPc; the others are static over simulated time.
 */
struct FRueAstrometry
{
	FString ReferenceFrame;
	double RightAscensionRad = 0.0;
	double DeclinationRad = 0.0;
	double DistanceM = 0.0;
	/** One-sigma (largest of the stated +/-) distance uncertainty; unset when the source states none. */
	TOptional<double> DistanceUncertaintyM;
	/**
	 * M10 proper motion: mu_alpha* = mu_alpha cos(delta) and mu_delta (rad/s), with the epoch of the
	 * position (s from J2000, TT). All three or none. Applied as linear space motion
	 * (Rue::Galactic::PropagateIcrsPc); there is no radial velocity.
	 */
	TOptional<double> ProperMotionRaCosDecRadPerS;
	TOptional<double> ProperMotionDecRadPerS;
	TOptional<double> PositionEpochSecondsSinceJ2000;
	bool HasProperMotion() const { return ProperMotionRaCosDecRadPerS.IsSet() && ProperMotionDecRadPerS.IsSet() && PositionEpochSecondsSinceJ2000.IsSet(); }
};

/** Integrated brightness (schema v2 "photometry", M7). */
struct FRuePhotometry
{
	double ApparentMagnitudeV = 0.0;
};

/** Mean temperature (schema v2 "temperature", M8): the board's "Avg Temp" row, from sourced data only. */
struct FRueTemperature
{
	double MeanK = 0.0;
	/** What the mean refers to: "surface", "1-bar level" (giant planets) or "effective" (stars). */
	FString Kind;
};

/**
 * Sourced position and velocity at an epoch (schema v2 "stateVector", M8), relative to the parent
 * (Center) in the given frame, of the object's system barycentre. Initial conditions for the optional
 * N-body mode.
 */
struct FRueSourcedStateVector
{
	double EpochSecondsSinceJ2000 = 0.0;
	FString ReferenceFrame;
	FRueObjectId Center;
	FVector3d PositionM = FVector3d::ZeroVector;
	FVector3d VelocityMPerS = FVector3d::ZeroVector;
	/** Total GM of the barycentre the state describes (planet plus satellites; m^3/s^2). */
	double SystemGravitationalParameterM3S2 = 0.0;
};

/** Shape family used for the illustrative particle imagery of a deep-sky object (M7). */
enum class ERueMorphologyModel : uint8
{
	BarredSpiral,
	Spiral,
	Lenticular,
	Elliptical,
	Irregular,
	EmissionNebula,
	PlanetaryNebula,
	SupernovaRemnant,
	OpenCluster,
	GlobularCluster
};

/**
 * Size and orientation of a deep-sky object (schema v2 "morphology", M7). Angular sizes and the
 * position angle are data; the particle imagery generated from the model is illustrative.
 */
struct FRueMorphology
{
	ERueMorphologyModel Model = ERueMorphologyModel::Spiral;
	/** Full angular extent along the major / minor axis (rad); unset when unknown. */
	TOptional<double> AngularMajorAxisRad;
	TOptional<double> AngularMinorAxisRad;
	/** Position angle of the major axis, east of north (rad); unset when unknown. */
	TOptional<double> PositionAngleRad;
	/** Radius of the visible extent (m). */
	double VisualRadiusM = 0.0;
};

/**
 * Catalog truth for one object: what it is and its sourced properties.
 * This is domain data. It is not simulation state and not a rendering representation.
 *
 * Every physical quantity is SI with a unit suffix. An unset TOptional means "unknown".
 * Absent data is never replaced by zero (SCIENTIFIC_DATA_POLICY.md).
 */
struct FRueCelestialBodyRecord
{
	FRueObjectId Id;
	FString Name;
	ERueObjectType ObjectType = ERueObjectType::Star;

	/** Unset for a root object (JSON null). */
	TOptional<FRueObjectId> ParentId;

	ERueClassification Classification = ERueClassification::Approximate;

	/** Provenance of the object's physical properties. */
	TOptional<FRueProvenance> Source;

	/** Optional revision of this object's data (not the schema version; DECISIONS.md ADR-010). */
	TOptional<int32> DataVersion;

	TArray<FString> Tags;

	// Physical properties.
	TOptional<double> MassKg;
	TOptional<double> MeanRadiusM;
	TOptional<double> GravitationalParameterM3S2;
	TOptional<FRueRadii> Radii;

	// Orbit summary relative to ParentId (schema v1 fields, or derived from Orbit in v2).
	TOptional<double> SemiMajorAxisM;
	TOptional<double> OrbitalPeriodS;
	/** Dimensionless; bound ellipses only (0 <= e < 1). */
	TOptional<double> Eccentricity;

	// Schema v2 blocks.
	TOptional<TRueSourced<FRueOrbitalElements>> Orbit;
	TOptional<TRueSourced<FRueRotationElements>> Rotation;
	TOptional<TRueSourced<FRueRingSystem>> Rings;
	TOptional<FRuePresentation> Presentation;

	// Schema v2 blocks for objects outside the star system (M7).
	TOptional<TRueSourced<FRueAstrometry>> Astrometry;
	TOptional<TRueSourced<FRuePhotometry>> Photometry;
	TOptional<TRueSourced<FRueMorphology>> Morphology;

	// M8 blocks.
	TOptional<TRueSourced<FRueTemperature>> Temperature;
	TOptional<TRueSourced<FRueSourcedStateVector>> StateVector;
};

namespace Rue
{
	/** Serialized morphology model name, e.g. "barred-spiral". */
	UNIVERSEEXPLORER_API const TCHAR* ToSerializedName(ERueMorphologyModel Model);
	UNIVERSEEXPLORER_API bool TryParseMorphologyModel(const FString& Text, ERueMorphologyModel& OutModel);
}

/** One validated catalog file. */
struct FRueCatalogDataset
{
	int32 SchemaVersion = 0;
	FRueObjectId DatasetId;
	ERueClassification Classification = ERueClassification::Approximate;
	FString Description;

	/** Free text (see AUDIT_M0.md spec gap 2). */
	FString Epoch;

	TOptional<FRueProvenance> Source;
	TArray<FRueCelestialBodyRecord> Objects;
	TArray<FString> Notes;

	/**
	 * Parents defined in another dataset that objects of this one may name (schema v2 "externalParents",
	 * M8; e.g. a fictional station around "earth"). The catalog accepts the dataset only when every one
	 * of them is already loaded.
	 */
	TArray<FRueObjectId> ExternalParents;

	/** Generator script and version for reproducible generated datasets (schema v2 "generator"). */
	FString GeneratorScript;
	FString GeneratorVersion;

	/** Where the dataset came from (file path or caller label); used in diagnostics. */
	FString SourceLabel;
};
