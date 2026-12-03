#include "Core/RueTimeScales.h"

#include "Core/RueSimulationClock.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	/** J2000.0 = 2000-01-01 12:00:00 TT. */
	const FDateTime J2000Tt(2000, 1, 1, 12, 0, 0);
	/** First day of UTC with leap seconds (MJD 41317 = 1972-01-01). */
	constexpr double UtcStartMjd = 41317.0;

	bool ParseExpiry(const FString& Text, FDateTime& Out)
	{
		// IERS style: "28 June 2027".
		static const TCHAR* Months[] = { TEXT("January"), TEXT("February"), TEXT("March"), TEXT("April"), TEXT("May"), TEXT("June"), TEXT("July"),
			TEXT("August"), TEXT("September"), TEXT("October"), TEXT("November"), TEXT("December") };
		TArray<FString> Parts;
		Text.ParseIntoArrayWS(Parts);
		if (Parts.Num() != 3)
		{
			return false;
		}
		const int32 Day = FCString::Atoi(*Parts[0]);
		const int32 Year = FCString::Atoi(*Parts[2]);
		for (int32 Month = 0; Month < 12; ++Month)
		{
			if (Parts[1].Equals(Months[Month], ESearchCase::IgnoreCase) && FDateTime::Validate(Year, Month + 1, Day, 0, 0, 0, 0))
			{
				Out = FDateTime(Year, Month + 1, Day);
				return true;
			}
		}
		return false;
	}
}

bool FRueLeapSecondTable::ParseJson(const FString& Text, FRueLeapSecondTable& OutTable, FString* OutError)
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
	FString Schema;
	int32 Version = 0;
	if (!Root->TryGetStringField(TEXT("schema"), Schema) || Schema != TEXT("rue.leap-seconds") || !Root->TryGetNumberField(TEXT("schemaVersion"), Version) || Version != 1)
	{
		return Fail(TEXT("expected schema 'rue.leap-seconds' version 1"));
	}
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	if (!Root->TryGetArrayField(TEXT("entries"), Rows) || Rows->IsEmpty())
	{
		return Fail(TEXT("no entries"));
	}
	FRueLeapSecondTable Table;
	for (int32 Index = 0; Index < Rows->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>* Row = nullptr;
		double Mjd = 0.0, Offset = 0.0;
		if (!(*Rows)[Index]->TryGetObject(Row) || !(*Row)->TryGetNumberField(TEXT("mjd"), Mjd) || !(*Row)->TryGetNumberField(TEXT("taiMinusUtcS"), Offset)
			|| !FMath::IsFinite(Mjd) || Offset != FMath::FloorToDouble(Offset))
		{
			return Fail(FString::Printf(TEXT("entries[%d]: expected mjd and an integer taiMinusUtcS"), Index));
		}
		if (!Table.Entries.IsEmpty() && (Mjd <= Table.Entries.Last().Mjd || Offset <= Table.Entries.Last().TaiMinusUtcS))
		{
			return Fail(FString::Printf(TEXT("entries[%d]: MJD and offset must increase"), Index));
		}
		Table.Entries.Add({ Mjd, static_cast<int32>(Offset) });
	}
	if (Table.Entries[0].Mjd != UtcStartMjd)
	{
		return Fail(TEXT("the table must start at 1972-01-01 (MJD 41317)"));
	}
	FString ExpiryText;
	if (Root->TryGetStringField(TEXT("expires"), ExpiryText) && !ExpiryText.IsEmpty() && !ParseExpiry(ExpiryText, Table.Expiry))
	{
		return Fail(FString::Printf(TEXT("unreadable expiry '%s'"), *ExpiryText));
	}
	OutTable = MoveTemp(Table);
	return true;
}

bool FRueLeapSecondTable::LoadFile(const FString& Path, FString* OutError)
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

int32 FRueLeapSecondTable::TaiMinusUtcAt(double UtcMjd) const
{
	int32 Offset = 0;
	for (const FRueLeapSecond& Entry : Entries)
	{
		if (UtcMjd >= Entry.Mjd)
		{
			Offset = Entry.TaiMinusUtcS;
		}
	}
	return Offset;
}

ERueUtcStatus FRueLeapSecondTable::TdbToUtc(double TdbSecondsSinceJ2000, FDateTime& OutUtc) const
{
	const double MinSeconds = (FDateTime::MinValue() - J2000Tt).GetTotalSeconds() + 100.0;
	const double MaxSeconds = (FDateTime::MaxValue() - J2000Tt).GetTotalSeconds() - 100.0;
	if (!IsValid() || !FMath::IsFinite(TdbSecondsSinceJ2000) || TdbSecondsSinceJ2000 < MinSeconds || TdbSecondsSinceJ2000 > MaxSeconds)
	{
		return ERueUtcStatus::BeforeUtc;
	}
	// TAI as a calendar instant, then UTC = TAI - (TAI - UTC); the offset is looked up at the UTC date
	// (one refinement handles the hour around a leap second).
	const FDateTime Tai = J2000Tt + FTimespan::FromSeconds(TdbSecondsSinceJ2000 - TtMinusTaiS);
	const FDateTime FirstGuess = Tai - FTimespan::FromSeconds(TaiMinusUtcAt(Tai.GetModifiedJulianDay()));
	const FDateTime Utc = Tai - FTimespan::FromSeconds(TaiMinusUtcAt(FirstGuess.GetModifiedJulianDay()));
	OutUtc = Utc;
	// UTC starts at 1972-01-01 00:00:00 UTC = TAI 00:00:10. For TAI in the 10 s before that, the first guess falls in
	// 1971, where the table has no offset, so the refinement would return UTC = TAI (10 s late) as if it were defined.
	if (FirstGuess.GetModifiedJulianDay() < UtcStartMjd || Utc.GetModifiedJulianDay() < UtcStartMjd)
	{
		return ERueUtcStatus::BeforeUtc;
	}
	return Utc > Expiry + FTimespan::FromDays(1.0) ? ERueUtcStatus::Estimated : ERueUtcStatus::Defined;
}

bool FRueLeapSecondTable::TtMinusUtcS(double TdbSecondsSinceJ2000, double& OutSeconds, bool& bOutEstimated) const
{
	FDateTime Utc;
	const ERueUtcStatus Status = TdbToUtc(TdbSecondsSinceJ2000, Utc);
	if (Status == ERueUtcStatus::BeforeUtc)
	{
		return false;
	}
	OutSeconds = TtMinusTaiS + TaiMinusUtcAt(Utc.GetModifiedJulianDay());
	bOutEstimated = Status == ERueUtcStatus::Estimated;
	return true;
}

FString FRueLeapSecondTable::FormatUtc(double TdbSecondsSinceJ2000) const
{
	FDateTime Utc;
	switch (TdbToUtc(TdbSecondsSinceJ2000, Utc))
	{
	case ERueUtcStatus::Defined:
		return Utc.ToString(TEXT("%Y-%m-%d %H:%M:%S UTC"));
	case ERueUtcStatus::Estimated:
		return Utc.ToString(TEXT("%Y-%m-%d %H:%M:%S UTC")) + TEXT(" (estimate)");
	case ERueUtcStatus::BeforeUtc:
	default:
		return FRueSimulationClock::FormatTdbCalendar(TdbSecondsSinceJ2000);
	}
}
