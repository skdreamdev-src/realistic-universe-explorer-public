#include "Core/RueSettings.h"

FRueClockConfig URueSettings::MakeClockConfig() const
{
	FRueClockConfig ClockConfig;
	ClockConfig.ScenarioStartSecondsSinceJ2000 = ScenarioStartSecondsSinceJ2000;
	ClockConfig.MinRate = MinTimeRate;
	ClockConfig.MaxRate = MaxTimeRate;
	return ClockConfig;
}
