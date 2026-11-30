#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueObjectId.h"

BEGIN_DEFINE_SPEC(FRueObjectIdSpec, "RUE.Core.ObjectId", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueObjectIdSpec)

void FRueObjectIdSpec::Define()
{
	Describe(TEXT("TryParse"), [this]()
	{
		It(TEXT("accepts canonical IDs"), [this]()
		{
			const TCHAR* Valid[] = { TEXT("sol"), TEXT("earth"), TEXT("rue.sample.solar-system"), TEXT("star_12"), TEXT("a"), TEXT("0"), TEXT("hd-209458-b") };
			for (const TCHAR* Text : Valid)
			{
				FRueObjectId Id;
				FString Error;
				TestTrue(FString::Printf(TEXT("'%s' parses (%s)"), Text, *Error), FRueObjectId::TryParse(Text, Id, &Error));
				TestTrue(FString::Printf(TEXT("'%s' round-trips"), Text), Id.ToString().Equals(Text, ESearchCase::CaseSensitive));
				TestTrue(TEXT("parsed ID is valid"), Id.IsValid());
			}
		});

		It(TEXT("rejects non-canonical IDs and leaves the output untouched"), [this]()
		{
			const FString TooLong = FString::ChrN(FRueObjectId::MaxLength + 1, TEXT('a'));
			const FString Invalid[] = {
				TEXT(""), TEXT("Earth"), TEXT("EARTH"), TEXT(" sol"), TEXT("sol "), TEXT(".sol"), TEXT("sol."),
				TEXT("-sol"), TEXT("sol_"), TEXT("a b"), TEXT("sol/earth"), TEXT("café"), TooLong };
			for (const FString& Text : Invalid)
			{
				FRueObjectId Id;
				FRueObjectId::TryParse(TEXT("sentinel"), Id);
				FString Error;
				TestFalse(FString::Printf(TEXT("'%s' is rejected"), *Text), FRueObjectId::TryParse(Text, Id, &Error));
				TestFalse(TEXT("an error reason is given"), Error.IsEmpty());
				TestEqual(TEXT("output untouched on failure"), Id.ToString(), FString(TEXT("sentinel")));
			}
		});

		It(TEXT("accepts the maximum length"), [this]()
		{
			FRueObjectId Id;
			TestTrue(TEXT("128 chars"), FRueObjectId::TryParse(FString::ChrN(FRueObjectId::MaxLength, TEXT('z')), Id));
		});
	});

	Describe(TEXT("Identity"), [this]()
	{
		It(TEXT("default ID is invalid and equal only to other invalid IDs"), [this]()
		{
			FRueObjectId Earth;
			FRueObjectId::TryParse(TEXT("earth"), Earth);
			TestFalse(TEXT("default invalid"), FRueObjectId().IsValid());
			TestTrue(TEXT("invalid == invalid"), FRueObjectId() == FRueObjectId());
			TestTrue(TEXT("invalid != earth"), FRueObjectId() != Earth);
		});

		It(TEXT("works as a map key with exact matching"), [this]()
		{
			FRueObjectId Earth, Mars, Earth2;
			FRueObjectId::TryParse(TEXT("earth"), Earth);
			FRueObjectId::TryParse(TEXT("mars"), Mars);
			FRueObjectId::TryParse(TEXT("earth"), Earth2);

			TMap<FRueObjectId, int32> Map;
			Map.Add(Earth, 3);
			Map.Add(Mars, 4);
			TestEqual(TEXT("two keys"), Map.Num(), 2);
			TestTrue(TEXT("equal IDs compare equal"), Earth == Earth2);
			TestEqual(TEXT("lookup by equal ID"), Map.FindRef(Earth2), 3);
		});
	});
}

#endif
