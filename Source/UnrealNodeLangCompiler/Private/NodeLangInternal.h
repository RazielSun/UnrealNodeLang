// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"

#include "NodeLangDocument.h"

// Private seam between NodeLang.cpp (entry points) and NodeLangConvert.cpp (library -> Unreal conversion).
// Keeps nodelang/nodelang.hpp out of every other translation unit.
namespace NodeLangPrivate
{
	/** Parses `Utf8` (already BOM-free) with the nodelang library and fills Out (declarations, header) and OutDiags. Lines and
	 *  columns are unaffected by a stripped BOM; the library's byte offsets are never exposed. */
	void ParseAndConvert(TConstArrayView<uint8> Utf8, const FString& File, FNodeLangDocument& Out, TArray<FNodeLangDiagnostic>& OutDiags);

	/** Fills Out.LineMap from the ORIGINAL buffer (BOM included). */
	void BuildLineMap(TConstArrayView<uint8> Original, int32 BomBytes, FNodeLangLineMap& Out);

	/** First byte offset of invalid UTF-8, or INDEX_NONE. */
	int32 FindInvalidUtf8(TConstArrayView<uint8> Bytes);

	// The library's `write` helpers (FNodeLangWriter), implemented in NodeLangConvert.cpp.
	bool WriteIsIdent(const FString& S);
	bool WriteIsNumber(const FString& S);
	FString WriteSanitizeIdent(const FString& S);
	FString WriteQuote(const FString& S);
	FString WriteTrimFloatZeros(const FString& S);
}
