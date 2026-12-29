// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"

#include "NodeLangDocument.h"
#include "NodeLangExprCompiler.h"

/**
 * API 2.3: what a dialect accepts in the `#! nodelang <M>.<m> <dialect> [N]` header. One rule per dialect, checked
 * by FNodeLang::CheckHeader; every dialect gets the same messages (NL0001, line 1).
 *  - Grammar M.m: from MinGrammar up to what the parser reads (FNodeLang::GetGrammarVersion). A newer grammar is already
 *    rejected by FNodeLang::Parse (NL0001), so CheckHeader adds nothing for it.
 *  - Dialect: compared ignoring case. A header without a dialect is an error when bRequired, accepted otherwise.
 *  - Dialect version N: the optional fourth field, MinDialectVersion..MaxDialectVersion. A header without it (every file
 *    written before API 2.3) means DefaultDialectVersion.
 */
struct FNodeLangHeaderRule
{
	FString Dialect;
	/** false: a file without a header (or a header without a dialect) is accepted as DefaultDialectVersion. */
	bool bRequired = true;
	int32 MinGrammarMajor = NODELANG_GRAMMAR_COMPAT_MAJOR;  // API 2.4: was the current grammar, which made every bump breaking
	int32 MinGrammarMinor = NODELANG_GRAMMAR_COMPAT_MINOR;
	int32 MinDialectVersion = 1;
	int32 MaxDialectVersion = 1;
	int32 DefaultDialectVersion = 1;

	FNodeLangHeaderRule() = default;
	explicit FNodeLangHeaderRule(FString InDialect, const bool bInRequired = true, const int32 InMinDialectVersion = 1, const int32 InMaxDialectVersion = 1)
		: Dialect(MoveTemp(InDialect)), bRequired(bInRequired), MinDialectVersion(InMinDialectVersion), MaxDialectVersion(InMaxDialectVersion), DefaultDialectVersion(InMinDialectVersion) {}
};

/** Static entry point for the NodeLang parser. UTF-8 is the only input encoding. */
struct UNREALNODELANGCOMPILER_API FNodeLang
{
	/** Parses a UTF-8 buffer. A leading BOM is stripped (and recorded in Out.bHadUtf8Bom). Returns false when any
	 *  error diagnostic was produced; Out is still filled as far as the parser recovered. */
	static bool Parse(TConstArrayView<uint8> Utf8, const FString& File, FNodeLangDocument& Out, TArray<FNodeLangDiagnostic>& OutDiags);
	static bool Parse(const FString& Source, const FString& File, FNodeLangDocument& Out, TArray<FNodeLangDiagnostic>& OutDiags);

	/** API 2.3: THE header check for dialects. Appends at most one error (NL0001, line 1, column 1) and returns
	 *  false for: a missing header (bRequired), a header without a dialect (bRequired), another dialect, a grammar older
	 *  than the rule's minimum, a dialect version outside Min..MaxDialectVersion; returns false without a new diagnostic
	 *  when the parser already rejected the header (grammar newer than it reads). OutDialectVersion (optional) receives
	 *  the effective dialect version: the header's N, or DefaultDialectVersion when N is not written or there is no header. */
	static bool CheckHeader(const FNodeLangDocument& Doc, const FNodeLangHeaderRule& Rule, const FString& File, TArray<FNodeLangDiagnostic>& OutDiags, int32* OutDialectVersion = nullptr);

	/** Before API 2.3: required header, dialect `Dialect` (now ignoring case), grammar Major.Minor or newer up to what the
	 *  parser reads (was: exactly Major.Minor), dialect version 1. Kept for source compatibility; it forwards to the rule
	 *  overload, so the messages are the same. New code passes a FNodeLangHeaderRule. */
	static bool CheckHeader(const FNodeLangDocument& Doc, FStringView Dialect, int32 Major, int32 Minor, const FString& File, TArray<FNodeLangDiagnostic>& OutDiags);

	/** API 2.3: canonical header text for exporters, "#! nodelang 0.4 pcg" or, with DialectVersion > 0, "#! nodelang 0.4 pcg 2". */
	static FString MakeHeader(FStringView Dialect, int32 DialectVersion = 0);

	/** API 2.3: the newest grammar version the parser reads (NODELANG_GRAMMAR_VERSION_MAJOR / _MINOR of the built module). */
	static void GetGrammarVersion(int32& OutMajor, int32& OutMinor);

	/** API 2.4 (G5): an asset path written without its object name gains it: "/Game/A/B" -> "/Game/A/B.B". A path
	 *  that already names its object ("/Game/A/B.C"), an empty string or one without '/' is returned unchanged. */
	static FString ResolveObjectPath(const FString& Path);

	/** True when any diagnostic is an error. */
	static bool HasErrors(TConstArrayView<FNodeLangDiagnostic> Diags);

	/** NODELANG_API_VERSION_MAJOR * 1000 + MINOR of the BUILT module (a bridge compiled against other headers can compare). */
	static int32 GetApiVersion();
};
