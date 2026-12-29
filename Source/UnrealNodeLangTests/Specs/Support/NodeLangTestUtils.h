// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"

#include "NodeLang.h"

namespace NodeLangTest
{
	/** Result of parsing a literal source; keeps the document, diagnostics and the outcome together. */
	struct FParsed
	{
		FNodeLangDocument Doc;
		TArray<FNodeLangDiagnostic> Diags;
		bool bOk = false;
	};

	inline FParsed ParseText(const FString& Source)
	{
		FParsed R;
		R.bOk = FNodeLang::Parse(Source, TEXT("test.ng"), R.Doc, R.Diags);
		return R;
	}

	inline TArray<uint8> ToUtf8(const FString& Source, const bool bBom)
	{
		TArray<uint8> Bytes;
		if (bBom) Bytes.Append({ 0xEF, 0xBB, 0xBF });
		const FTCHARToUTF8 Utf8(*Source, Source.Len());
		Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		return Bytes;
	}
}
