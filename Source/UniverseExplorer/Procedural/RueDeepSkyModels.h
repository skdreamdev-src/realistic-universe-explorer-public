#pragma once

#include "CoreMinimal.h"
#include "Astronomy/RueCelestialBody.h"
#include "Astronomy/RueGalacticFrame.h"
#include "Procedural/RueGalaxyModel.h"

/**
 * Illustrative particle imagery for real deep-sky objects (M7, ADR-025): galaxy types (spiral,
 * barred spiral, lenticular, elliptical, irregular), nebulae (emission, planetary, supernova
 * remnant) and star clusters (open, globular). The sky position, distance, angular size, position
 * angle, axis ratio and (for galaxies) integrated V magnitude are sourced catalog data; the
 * particle structure inside that envelope is procedural and labelled as such in the UI.
 */
namespace Rue::DeepSky
{
	/** Absolute V magnitude of the Sun (Willmer 2018, ApJS 236, 47). */
	inline constexpr double SunAbsoluteMagnitudeV = 4.81;

	/** Particle count used for a model. */
	UNIVERSEEXPLORER_API int32 ParticleBudget(ERueMorphologyModel Model);

	/**
	 * Total luminosity (Lsun, V band) from the integrated magnitude and distance (no extinction
	 * correction) when the record has photometry; otherwise an illustrative value for the model.
	 */
	UNIVERSEEXPLORER_API double TotalLuminositySolar(const FRueCelestialBodyRecord& Record, bool& bOutSourced);

	/**
	 * Object frame -> ICRS: rows are the object's axes in ICRS. X is the major axis on the sky
	 * (position angle east of north), Z the disc normal inclined by acos(axis ratio) from the line
	 * of sight (thin-disc approximation; the sign of the tilt is not known and is fixed). Without a
	 * position angle the orientation is drawn from Seed (illustrative).
	 */
	UNIVERSEEXPLORER_API Rue::Galactic::FRueRotation3 ObjectAxesInIcrs(const FRueCelestialBodyRecord& Record, uint64 Seed);

	/** Particles in the object frame (pc). Empty when the record has no morphology. Deterministic for a seed. */
	UNIVERSEEXPLORER_API void GenerateParticles(const FRueCelestialBodyRecord& Record, const FRueGenerationProfile& Stars, uint64 Seed,
		TArray<FRueGalaxyParticle>& OutParticles);

	/** Seed for an object's imagery: hash of its stable ID mixed with a galaxy seed. */
	UNIVERSEEXPLORER_API uint64 SeedFor(const FRueObjectId& Id, uint64 GalaxySeed);
}
