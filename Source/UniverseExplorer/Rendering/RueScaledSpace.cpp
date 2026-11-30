#include "Rendering/RueScaledSpace.h"

#include "Astronomy/RueCoordinateFrames.h"

double Rue::ScaledSpace::CompressDistanceM(double DistanceM)
{
	if (!(DistanceM > LinearRangeM))
	{
		return FMath::Max(DistanceM, 0.0);
	}
	return LinearRangeM * (1.0 + FMath::Loge(DistanceM / LinearRangeM));
}

Rue::ScaledSpace::FPlacement Rue::ScaledSpace::Place(const FVector3d& CameraRelativeDomainM)
{
	FPlacement Placement;
	const double Distance = CameraRelativeDomainM.Size();
	Placement.DistanceM = Distance;
	if (!(Distance > 0.0) || !FMath::IsFinite(Distance))
	{
		return Placement;
	}
	const double Compressed = CompressDistanceM(Distance);
	Placement.SizeScale = Compressed / Distance;
	Placement.PositionUU = Rue::Coordinates::DomainMetersToUnrealUnits(CameraRelativeDomainM * Placement.SizeScale);
	return Placement;
}
