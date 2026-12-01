#pragma once

#include "CoreMinimal.h"
#include "Procedural/RueGalaxyModel.h"

class FRueRandom;

/**
 * Evolved stars of the procedural galaxy (M11, ADR-030): the simple population model behind the red
 * giants and white dwarfs of FRueEvolvedStarsProfile. Pure functions; solar units unless stated.
 *
 * - Main-sequence lifetime t(M) = t_sun M / L(M), with the star profile's zero-age luminosity relation.
 * - Constant star formation over the disc age: a star of mass M born at a uniformly random time is a
 *   giant if its age lies in [t, (1 + f) t] and a white dwarf, cooling since (1 + f) t, if older.
 * - White dwarfs: M_final = a M_initial + b (Kalirai et al. 2008); luminosity and surface gravity from the
 *   Montreal 0.60 Msun cooling sequence, interpolated in log age; at other masses L scales with M at
 *   fixed age (Mestel 1952) and the radius with the zero-temperature Nauenberg (1972) relation.
 */
namespace Rue::Evolution
{
	/** Progenitor-mass cells (Msun) with weights, sampled log-uniformly inside a chosen cell. */
	struct FRueMassCells
	{
		TArray<double> MinSolar;
		TArray<double> MaxSolar;
		TArray<double> Weights;
		double Total() const;
	};

	inline constexpr int32 ProgenitorCells = 240;
	/** Lowest progenitor mass considered (Msun): far below the main-sequence turn-off of any disc age the parser accepts. */
	inline constexpr double MinProgenitorMassSolar = 0.6;

	UNIVERSEEXPLORER_API double MainSequenceLifetimeGyr(const FRueEvolvedStarsProfile& Model, double MassSolar);
	UNIVERSEEXPLORER_API double WhiteDwarfMassSolar(const FRueEvolvedStarsProfile& Model, double InitialMassSolar);

	/** log10 L of a white dwarf of MassSolar at CoolingAgeGyr (inside the cooling table's age range). */
	UNIVERSEEXPLORER_API double WhiteDwarfLogLuminositySolar(const FRueEvolvedStarsProfile& Model, double MassSolar, double CoolingAgeGyr);
	/** Inverse of WhiteDwarfLogLuminositySolar: the cooling age (Gyr); outside the table's luminosities the end ages. */
	UNIVERSEEXPLORER_API double WhiteDwarfCoolingAgeGyr(const FRueEvolvedStarsProfile& Model, double MassSolar, double LogLuminositySolar);
	/** Radius (Rsun): the cooling sequence's radius at that age scaled by the Nauenberg relation's mass dependence. */
	UNIVERSEEXPLORER_API double WhiteDwarfRadiusSolar(const FRueEvolvedStarsProfile& Model, double MassSolar, double CoolingAgeGyr);

	/** Progenitor masses of the giants alive today: IMF x time spent as a giant within the disc age. */
	UNIVERSEEXPLORER_API FRueMassCells GiantProgenitorCells(const FRueEvolvedStarsProfile& Model);
	/**
	 * Progenitor masses of today's white dwarfs with log L in [LogLuminosityMin, LogLuminosityMax): IMF x the
	 * span of cooling ages (constant star formation) giving such luminosities. The totals over bands divided
	 * by the total for all luminosities are the bands' shares of the white dwarfs.
	 */
	UNIVERSEEXPLORER_API FRueMassCells WhiteDwarfProgenitorCells(const FRueEvolvedStarsProfile& Model, double LogLuminosityMin, double LogLuminosityMax);

	/**
	 * A red giant of the bin: log L uniform in the bin, log Teff normal (redrawn beyond 3 sigma), mass from the
	 * progenitor cells (GiantProgenitorCells). SpectralClass is left for the caller (it needs the star profile).
	 */
	UNIVERSEEXPLORER_API Rue::Procedural::FRueGeneratedStar SampleGiant(const FRueEvolvedStarsProfile& Model, const FRueGiantLuminosityBin& Bin,
		TConstArrayView<double> CellMinSolar, TConstArrayView<double> CellMaxSolar, TConstArrayView<double> CellWeights, FRueRandom& Random);
	/**
	 * A white dwarf with log L in [LogLuminosityMin, LogLuminosityMax): progenitor from the band's cells
	 * (WhiteDwarfProgenitorCells), cooling age uniform over the ages giving those luminosities. SpectralClass "D".
	 */
	UNIVERSEEXPLORER_API Rue::Procedural::FRueGeneratedStar SampleWhiteDwarf(const FRueEvolvedStarsProfile& Model,
		TConstArrayView<double> CellMinSolar, TConstArrayView<double> CellMaxSolar, TConstArrayView<double> CellWeights,
		double LogLuminosityMin, double LogLuminosityMax, FRueRandom& Random);
}
