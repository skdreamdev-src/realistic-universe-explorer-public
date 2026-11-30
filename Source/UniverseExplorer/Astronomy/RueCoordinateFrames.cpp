#include "Astronomy/RueCoordinateFrames.h"

namespace
{
	constexpr double UnitQuaternionTolerance = 1.0e-6;

	FVector3d TransformUp(const FRueFrameTransform& ToParent, const FVector3d& PointInChildM)
	{
		return ToParent.RotationToParent.RotateVector(PointInChildM) + ToParent.OriginInParentM;
	}

	FVector3d TransformDown(const FRueFrameTransform& ToParent, const FVector3d& PointInParentM)
	{
		return ToParent.RotationToParent.UnrotateVector(PointInParentM - ToParent.OriginInParentM);
	}

	bool SetError(FString* OutError, const FString& Message)
	{
		if (OutError)
		{
			*OutError = Message;
		}
		return false;
	}
}

bool FRueFrameGraph::ValidateAndNormalize(const FRueFrameTransform& In, FRueFrameTransform& Out, FString* OutError)
{
	if (!Rue::Coordinates::IsFinite(In.OriginInParentM))
	{
		return SetError(OutError, TEXT("frame origin is not finite"));
	}
	const FQuat4d& Q = In.RotationToParent;
	if (!FMath::IsFinite(Q.X) || !FMath::IsFinite(Q.Y) || !FMath::IsFinite(Q.Z) || !FMath::IsFinite(Q.W))
	{
		return SetError(OutError, TEXT("frame rotation is not finite"));
	}
	if (FMath::Abs(Q.SizeSquared() - 1.0) > UnitQuaternionTolerance)
	{
		return SetError(OutError, FString::Printf(TEXT("frame rotation is not a unit quaternion (|q|^2 = %.17g)"), Q.SizeSquared()));
	}
	Out.OriginInParentM = In.OriginInParentM;
	Out.RotationToParent = Q.GetNormalized();
	return true;
}

bool FRueFrameGraph::AddRootFrame(const FRueObjectId& FrameId, FString* OutError)
{
	if (!FrameId.IsValid())
	{
		return SetError(OutError, TEXT("frame ID is invalid"));
	}
	if (Frames.Contains(FrameId))
	{
		return SetError(OutError, FString::Printf(TEXT("frame '%s' already exists"), *FrameId.ToString()));
	}
	Frames.Add(FrameId, FFrameNode());
	return true;
}

bool FRueFrameGraph::AddFrame(const FRueObjectId& FrameId, const FRueObjectId& ParentFrameId, const FRueFrameTransform& ToParent, FString* OutError)
{
	if (!FrameId.IsValid())
	{
		return SetError(OutError, TEXT("frame ID is invalid"));
	}
	if (Frames.Contains(FrameId))
	{
		return SetError(OutError, FString::Printf(TEXT("frame '%s' already exists"), *FrameId.ToString()));
	}
	const FFrameNode* Parent = Frames.Find(ParentFrameId);
	if (!Parent)
	{
		return SetError(OutError, FString::Printf(TEXT("parent frame '%s' does not exist"), *ParentFrameId.ToString()));
	}

	FFrameNode Node;
	if (!ValidateAndNormalize(ToParent, Node.ToParent, OutError))
	{
		return false;
	}
	Node.ParentId = ParentFrameId;
	Node.Depth = Parent->Depth + 1;
	Frames.Add(FrameId, MoveTemp(Node));
	return true;
}

bool FRueFrameGraph::SetTransform(const FRueObjectId& FrameId, const FRueFrameTransform& ToParent, FString* OutError)
{
	FFrameNode* Node = Frames.Find(FrameId);
	if (!Node)
	{
		return SetError(OutError, FString::Printf(TEXT("frame '%s' does not exist"), *FrameId.ToString()));
	}
	if (!Node->ParentId.IsSet())
	{
		return SetError(OutError, FString::Printf(TEXT("frame '%s' is a root frame and has no transform"), *FrameId.ToString()));
	}
	FRueFrameTransform Normalized;
	if (!ValidateAndNormalize(ToParent, Normalized, OutError))
	{
		return false;
	}
	Node->ToParent = Normalized;
	return true;
}

bool FRueFrameGraph::TransformPoint(const FRueObjectId& FromFrameId, const FRueObjectId& ToFrameId, const FVector3d& PointInFromM, FVector3d& OutPointInToM) const
{
	const FFrameNode* FromNode = Frames.Find(FromFrameId);
	const FFrameNode* ToNode = Frames.Find(ToFrameId);
	if (!FromNode || !ToNode || !Rue::Coordinates::IsFinite(PointInFromM))
	{
		return false;
	}

	// Walk the deeper side up until both are at the same depth, then both up to the common ancestor.
	FVector3d Point = PointInFromM;
	FRueObjectId UpId = FromFrameId;
	const FFrameNode* UpNode = FromNode;
	FRueObjectId DownId = ToFrameId;
	const FFrameNode* DownNode = ToNode;
	TArray<const FFrameNode*, TInlineAllocator<16>> DescentPath; // child-most first

	while (UpNode->Depth > DownNode->Depth)
	{
		Point = TransformUp(UpNode->ToParent, Point);
		UpId = *UpNode->ParentId;
		UpNode = &Frames.FindChecked(UpId);
	}
	while (DownNode->Depth > UpNode->Depth)
	{
		DescentPath.Add(DownNode);
		DownId = *DownNode->ParentId;
		DownNode = &Frames.FindChecked(DownId);
	}
	while (UpId != DownId)
	{
		if (!UpNode->ParentId.IsSet() || !DownNode->ParentId.IsSet())
		{
			return false; // Different trees.
		}
		Point = TransformUp(UpNode->ToParent, Point);
		UpId = *UpNode->ParentId;
		UpNode = &Frames.FindChecked(UpId);

		DescentPath.Add(DownNode);
		DownId = *DownNode->ParentId;
		DownNode = &Frames.FindChecked(DownId);
	}

	for (int32 Index = DescentPath.Num() - 1; Index >= 0; --Index)
	{
		Point = TransformDown(DescentPath[Index]->ToParent, Point);
	}
	OutPointInToM = Point;
	return true;
}

ERueRenderConversionResult Rue::Coordinates::ToRenderSpace(const FRueFrameGraph& Graph, const FRueRenderOrigin& Origin,
	const FRueObjectId& PointFrameId, const FVector3d& PointM, FVector3d& OutRenderUU, double MaxDistanceUU)
{
	if (!Graph.HasFrame(Origin.FrameId) || !Graph.HasFrame(PointFrameId))
	{
		return ERueRenderConversionResult::UnknownFrame;
	}
	if (!IsFinite(PointM) || !IsFinite(Origin.PositionInFrameM))
	{
		return ERueRenderConversionResult::NonFinite;
	}

	FVector3d PointInOriginFrameM;
	if (!Graph.TransformPoint(PointFrameId, Origin.FrameId, PointM, PointInOriginFrameM))
	{
		return ERueRenderConversionResult::UnknownFrame;
	}

	const FVector3d RenderUU = DomainMetersToUnrealUnits(PointInOriginFrameM - Origin.PositionInFrameM);
	if (!IsFinite(RenderUU))
	{
		return ERueRenderConversionResult::NonFinite;
	}
	if (RenderUU.Size() > MaxDistanceUU)
	{
		return ERueRenderConversionResult::BeyondRenderRange;
	}
	OutRenderUU = RenderUU;
	return ERueRenderConversionResult::Ok;
}
