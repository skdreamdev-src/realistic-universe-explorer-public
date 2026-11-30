#include "Core/RueObjectId.h"

namespace
{
	bool IsIdAlphaNumeric(TCHAR C)
	{
		return (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9'));
	}

	bool IsIdSeparator(TCHAR C)
	{
		return C == TEXT('.') || C == TEXT('-') || C == TEXT('_');
	}
}

bool FRueObjectId::IsCanonical(const FString& Text, FString* OutError)
{
	auto Fail = [OutError](const FString& Reason)
	{
		if (OutError)
		{
			*OutError = Reason;
		}
		return false;
	};

	if (Text.IsEmpty())
	{
		return Fail(TEXT("ID is empty"));
	}
	if (Text.Len() > MaxLength)
	{
		return Fail(FString::Printf(TEXT("ID is %d characters long (maximum %d)"), Text.Len(), MaxLength));
	}
	for (int32 Index = 0; Index < Text.Len(); ++Index)
	{
		const TCHAR C = Text[Index];
		if (!IsIdAlphaNumeric(C) && !IsIdSeparator(C))
		{
			return Fail(FString::Printf(TEXT("ID '%s' contains invalid character at index %d (allowed: a-z 0-9 . - _)"), *Text, Index));
		}
	}
	if (!IsIdAlphaNumeric(Text[0]) || !IsIdAlphaNumeric(Text[Text.Len() - 1]))
	{
		return Fail(FString::Printf(TEXT("ID '%s' must start and end with a-z or 0-9"), *Text));
	}
	return true;
}

bool FRueObjectId::TryParse(const FString& Text, FRueObjectId& OutId, FString* OutError)
{
	if (!IsCanonical(Text, OutError))
	{
		return false;
	}
	OutId.Value = Text;
	return true;
}
