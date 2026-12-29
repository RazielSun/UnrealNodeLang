// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"

#include "NodeLang.h"

/**
 * API 2.3 (wave 5): what every dialect repeats, in one place. A dialect = header rule + its own meaning of declarations;
 * this helper carries the rest so a new dialect starts at "for each declaration":
 *
 *   TArray<FNodeLangDiagnostic> Diags;
 *   FNodeLangDocument Doc;
 *   FNodeLang::Parse(Text, File, Doc, Diags);
 *   FNodeLangDialect Dialect(FNodeLangHeaderRule(TEXT("mydialect"), false), File, Diags);
 *   Dialect.CheckHeader(Doc);
 *   Dialect.Forbid(Doc, ENodeLangConstruct::Blocks | ENodeLangConstruct::Bodies | ENodeLangConstruct::Edges);
 *   for (const FNodeLangDecl& D : Doc.Decls) if (!Known(D.Callee)) Dialect.Error(D.CalleeLocation, TEXT("unknown node type"));
 *   return !Dialect.HasErrors();
 *
 * The same diagnostics shape everywhere: File, one-based line and UTF-8 byte column, severity, and Code 0 for dialect
 * errors (the NL0001-NL0004 codes stay the parser's; CheckHeader uses NL0001).
 */
enum class ENodeLangConstruct : uint16
{
	None = 0,
	Blocks = 1 << 0,     // `{ ... }` after a statement (and anonymous sections `name { }`)
	Bodies = 1 << 1,     // `""" ... """`
	Edges = 1 << 2,      // `a -> b`
	Anonymous = 1 << 3,  // `Callee(args)` without `name =`
	Pos = 1 << 4,        // `@pos(x, y)`
	Params = 1 << 5,     // `param Name: Type`
	Pins = 1 << 6,       // `input Name: Type`, `output Name: Type`
	Outputs = 1 << 7,    // `output ref [-> Pin]`
};
ENUM_CLASS_FLAGS(ENodeLangConstruct);

class UNREALNODELANGCOMPILER_API FNodeLangDialect
{
public:
	/** Diagnostics are appended to OutDiags (usually the array FNodeLang::Parse filled). */
	FNodeLangDialect(FNodeLangHeaderRule InRule, FString InFile, TArray<FNodeLangDiagnostic>& OutDiags);

	const FNodeLangHeaderRule& GetRule() const { return Rule; }
	const FString& GetFile() const { return File; }

	/** FNodeLang::CheckHeader with this dialect's rule; returns the effective dialect version (0 when the header failed). */
	int32 CheckHeader(const FNodeLangDocument& Doc);

	FNodeLangDiagnostic& Error(const FNodeLangLocation& Where, FString Message, int32 Code = 0);
	FNodeLangDiagnostic& Warning(const FNodeLangLocation& Where, FString Message, int32 Code = 0);
	/** True when any diagnostic in the array (parser's included) is an error. */
	bool HasErrors() const { return FNodeLang::HasErrors(Diags); }

	/**
	 * One error per top-level use of a forbidden construct: "<construct> is not <dialect> syntax", at the construct.
	 * With bRemove the offending declarations (and declarations of the forbidden kinds) are dropped from Doc so the
	 * dialect never sees them. Returns the number of errors added.
	 */
	int32 Forbid(FNodeLangDocument& Doc, ENodeLangConstruct Forbidden, bool bRemove = true);

	/**
	 * For exporters: the NodeLang literal for FProperty::ExportText (PPF_None) of P's value. Strings, names and
	 * texts are always quoted (never a number, bool or word); float zeros are trimmed only from numeric-only text (numbers,
	 * bools, enums, and structs / containers of them); the rest goes through FNodeLangWriter::LiteralFromExportText.
	 * P may be null (then: LiteralFromExportText without trimming).
	 */
	static FString LiteralForProperty(const FProperty* P, const FString& ExportText);
	/** Numbers, bools, enums and structs / arrays / sets / maps made only of them (LiteralForProperty's trimming rule). */
	static bool IsNumericOnly(const FProperty* P);

private:
	FNodeLangHeaderRule Rule;
	FString File;
	TArray<FNodeLangDiagnostic>& Diags;
};
