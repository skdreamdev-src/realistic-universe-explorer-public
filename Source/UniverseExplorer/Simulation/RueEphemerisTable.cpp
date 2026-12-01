#include "Simulation/RueEphemerisTable.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool FRueEphemerisTable::ParseJson(const FString& Text, FRueEphemerisTable& OutTable, FString* OutError)
{
	auto Fail = [OutError](const FString& Message)
	{
		if (OutError)
		{
			*OutError = Message;
		}
		return false;
	};
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		return Fail(TEXT("not a JSON object"));
	}
	FString Schema, BodyText, CenterText, Frame, TimeScale, Interpolation;
	int32 Version = 0;
	if (!Root->TryGetStringField(TEXT("schema"), Schema) || Schema != TEXT("rue.ephemeris-table") || !Root->TryGetNumberField(TEXT("schemaVersion"), Version) || Version != 1)
	{
		return Fail(TEXT("expected schema 'rue.ephemeris-table' version 1"));
	}
	FRueEphemerisTable Table;
	if (!Root->TryGetStringField(TEXT("body"), BodyText) || !FRueObjectId::TryParse(BodyText, Table.Body)
		|| !Root->TryGetStringField(TEXT("center"), CenterText) || !FRueObjectId::TryParse(CenterText, Table.Center))
	{
		return Fail(TEXT("body and center must be valid object IDs"));
	}
	if (!Root->TryGetStringField(TEXT("referenceFrame"), Frame) || Frame != TEXT("ecliptic-j2000")
		|| !Root->TryGetStringField(TEXT("timeScale"), TimeScale) || TimeScale != TEXT("TDB")
		|| !Root->TryGetStringField(TEXT("interpolation"), Interpolation) || Interpolation != TEXT("cubic-hermite"))
	{
		return Fail(TEXT("supported: referenceFrame 'ecliptic-j2000', timeScale 'TDB', interpolation 'cubic-hermite'"));
	}
	double Count = 0.0;
	if (!Root->TryGetNumberField(TEXT("startSecondsSinceJ2000"), Table.StartS) || !FMath::IsFinite(Table.StartS)
		|| !Root->TryGetNumberField(TEXT("stepS"), Table.StepS) || !(Table.StepS > 0.0) || !FMath::IsFinite(Table.StepS)
		|| !Root->TryGetNumberField(TEXT("count"), Count))
	{
		return Fail(TEXT("startSecondsSinceJ2000, a positive stepS and count are required"));
	}
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	if (!Root->TryGetArrayField(TEXT("rows"), Rows) || Rows->Num() < 2 || Rows->Num() != static_cast<int32>(Count))
	{
		return Fail(TEXT("rows must hold 'count' (>= 2) samples"));
	}
	Table.Samples.Reserve(Rows->Num());
	for (int32 Index = 0; Index < Rows->Num(); ++Index)
	{
		const TArray<TSharedPtr<FJsonValue>>* Cells = nullptr;
		if (!(*Rows)[Index]->TryGetArray(Cells) || Cells->Num() != 6)
		{
			return Fail(FString::Printf(TEXT("rows[%d]: expected 6 numbers"), Index));
		}
		double V[6];
		for (int32 Cell = 0; Cell < 6; ++Cell)
		{
			if (!(*Cells)[Cell]->TryGetNumber(V[Cell]) || !FMath::IsFinite(V[Cell]))
			{
				return Fail(FString::Printf(TEXT("rows[%d][%d]: expected a finite number"), Index, Cell));
			}
		}
		Table.Samples.Add({ FVector3d(V[0], V[1], V[2]), FVector3d(V[3], V[4], V[5]) });
	}
	const TSharedPtr<FJsonObject>* Source = nullptr;
	if (Root->TryGetObjectField(TEXT("source"), Source))
	{
		(*Source)->TryGetStringField(TEXT("sourceName"), Table.SourceName);
	}
	OutTable = MoveTemp(Table);
	return true;
}

bool FRueEphemerisTable::LoadFile(const FString& Path, FString* OutError)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		if (OutError)
		{
			*OutError = TEXT("cannot read ") + Path;
		}
		return false;
	}
	return ParseJson(Text, *this, OutError);
}

bool FRueEphemerisTable::IsInRange(double TimeSecondsSinceJ2000) const
{
	return IsValid() && FMath::IsFinite(TimeSecondsSinceJ2000) && TimeSecondsSinceJ2000 >= StartS && TimeSecondsSinceJ2000 <= GetEndSecondsSinceJ2000();
}

bool FRueEphemerisTable::Evaluate(double TimeSecondsSinceJ2000, FVector3d& OutPositionM, FVector3d& OutVelocityMPerS) const
{
	if (!IsInRange(TimeSecondsSinceJ2000))
	{
		return false;
	}
	const double Offset = (TimeSecondsSinceJ2000 - StartS) / StepS;
	const int32 Index = FMath::Clamp(static_cast<int32>(FMath::FloorToDouble(Offset)), 0, Samples.Num() - 2);
	const double S = Offset - Index;
	const FSample& A = Samples[Index];
	const FSample& B = Samples[Index + 1];
	const double S2 = S * S;
	const double S3 = S2 * S;
	// Hermite basis and its derivative (d/ds); velocities scale by the interval length.
	const double H00 = 2.0 * S3 - 3.0 * S2 + 1.0, H10 = S3 - 2.0 * S2 + S, H01 = -2.0 * S3 + 3.0 * S2, H11 = S3 - S2;
	const double D00 = 6.0 * S2 - 6.0 * S, D10 = 3.0 * S2 - 4.0 * S + 1.0, D01 = -6.0 * S2 + 6.0 * S, D11 = 3.0 * S2 - 2.0 * S;
	OutPositionM = A.PositionM * H00 + A.VelocityMPerS * (H10 * StepS) + B.PositionM * H01 + B.VelocityMPerS * (H11 * StepS);
	OutVelocityMPerS = (A.PositionM * D00 + B.PositionM * D01) / StepS + A.VelocityMPerS * D10 + B.VelocityMPerS * D11;
	return true;
}
