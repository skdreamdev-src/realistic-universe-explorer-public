#pragma once

#include "CoreMinimal.h"
#include "RueObjectId.generated.h"

/**
 * Stable, globally unique identifier of a universe object or dataset (RUE-002).
 *
 * Canonical form: 1..MaxLength characters from [a-z0-9._-], starting and ending with [a-z0-9].
 * Uppercase is rejected, so comparisons are always case-sensitive. FString's default ==
 * is case-insensitive, so it is never used for IDs.
 *
 * Only TryParse can produce a valid ID. A default-constructed ID is invalid (IsValid() == false)
 * and means "no object".
 */
USTRUCT(BlueprintType)
struct UNIVERSEEXPLORER_API FRueObjectId
{
	GENERATED_BODY()

	static constexpr int32 MaxLength = 128;

	FRueObjectId() = default;

	/** Parses Text as a canonical ID. On failure returns false, leaves OutId untouched and optionally explains why. */
	static bool TryParse(const FString& Text, FRueObjectId& OutId, FString* OutError = nullptr);

	/** True if Text is a canonical ID string. */
	static bool IsCanonical(const FString& Text, FString* OutError = nullptr);

	bool IsValid() const { return !Value.IsEmpty(); }

	/** Canonical string form; empty for an invalid ID. */
	const FString& ToString() const { return Value; }

	bool operator==(const FRueObjectId& Other) const { return Value.Equals(Other.Value, ESearchCase::CaseSensitive); }
	bool operator!=(const FRueObjectId& Other) const { return !(*this == Other); }

	/** FString hashing is case-insensitive; that is consistent with case-sensitive equality. */
	friend uint32 GetTypeHash(const FRueObjectId& Id) { return GetTypeHash(Id.Value); }

private:
	UPROPERTY(VisibleAnywhere, Category = "Universe")
	FString Value;
};
