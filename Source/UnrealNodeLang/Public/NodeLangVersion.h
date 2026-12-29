// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

/**
 * Wrapper API version for bridges and dialect plugins. MAJOR changes break source compatibility; MINOR adds.
 *  1.0 = 0.4 pack.
 *  1.1 = Pos, locations of names/callees/keys, FNodeLangWriter, IsEmptySlot/ToImportText, Find/HasErrors.
 *  2.0 = two modules: NodeLang is the runtime (FNodeLangExpr, environment, VM); NodeLangCompiler holds the document
 *        parser and the NLX compiler (NodeLang.h, NodeLangDocument.h, NodeLangExprCompiler.h). Compact FNodeLangExpr
 *        serialization with its own version; Source is not cooked; FNodeLangExpr::IsSet.
 *  2.1 = FNodeLangEnvironment validation (GetErrors/HasErrors, INDEX_NONE for rejected declarations), move construction,
 *        cached GetHash; FNodeLangDiagnostic::Code; numbers parsed independently of the C locale.
 *  2.2 = names, enum values and functions match ignoring case (FNodeLangEnvironment::SetCaseInsensitiveNames, on by
 *        default; hash unchanged). NodeLangEvaluate(Expr, Environment, Context, Out, Offset) and
 *        FNodeLangEnvironment::NumFunctions. FNodeLangExprDiagnostic / FNodeLangExprNode::CharOffset, CharLength.
 *        A corrupt compact FNodeLangExpr loads as an empty expression (archive error), never half-read.
 *  2.3 = header contract `#! nodelang <M>.<m> <dialect> [N]` -- the dialect's own version N (FNodeLangHeader::
 *        DialectVersion), FNodeLangHeaderRule + FNodeLang::CheckHeader(Doc, Rule, ...) as the one header check (dialect
 *        ignoring case, grammar >= minimum, dialect version range, same messages everywhere), FNodeLang::MakeHeader,
 *        GetGrammarVersion, NODELANG_GRAMMAR_VERSION_*. NODELANG_API_AT_LEAST / NODELANG_REQUIRE_API.
 *        Later in 2.3: IsSet in cooked builds, VM result type checks, deprecated 3-argument evaluate (CHANGELOG.md).
 *  2.4 = grammar 0.5: ENodeLangValueKind Expr..Path with Items / Keys, FNodeLangDecl::Doc, FNodeLangValue::LocationAt,
 *        FNodeLang::ResolveObjectPath, NODELANG_GRAMMAR_COMPAT_* as the header rule's default minimum.
 *
 * Consumers state the API they are written against, once, in one .cpp of their module:
 *   NODELANG_REQUIRE_API(2, 3);
 * A NodeLang copy with another MAJOR or an older MINOR then fails at compile time with a message naming the version;
 * a binary package can also compare FNodeLang::GetApiVersion() (MAJOR * 1000 + MINOR) at runtime.
 */
#define NODELANG_API_VERSION_MAJOR 2
#define NODELANG_API_VERSION_MINOR 4
/** MAJOR * 1000 + MINOR, the value FNodeLang::GetApiVersion() returns for the built module. */
#define NODELANG_API_VERSION (NODELANG_API_VERSION_MAJOR * 1000 + NODELANG_API_VERSION_MINOR)

/** True when the NodeLang headers being compiled provide API Major.Minor: the same MAJOR and at least that MINOR. */
#define NODELANG_API_AT_LEAST(Major, Minor) (NODELANG_API_VERSION_MAJOR == (Major) && NODELANG_API_VERSION_MINOR >= (Minor))

/** compile-time requirement on the NodeLang API, e.g. NODELANG_REQUIRE_API(2, 3); (a statement; namespace or block scope). */
#define NODELANG_REQUIRE_API(Major, Minor) \
	static_assert(NODELANG_API_AT_LEAST(Major, Minor), "this plugin needs NodeLang API " #Major "." #Minor " (same major, minor or newer): update NodeLang or port the plugin")

/** The newest NodeLang text grammar the parser reads: `#! nodelang 0.5 ...` (the library's supported_major / _minor). */
#define NODELANG_GRAMMAR_VERSION_MAJOR 0
#define NODELANG_GRAMMAR_VERSION_MINOR 5
/** API 2.4: the oldest grammar whose files the parser still reads to the same tree (0.5 added syntax, removed none).
 *  FNodeLangHeaderRule defaults to it, so a grammar bump does not reject every existing file's header. */
#define NODELANG_GRAMMAR_COMPAT_MAJOR 0
#define NODELANG_GRAMMAR_COMPAT_MINOR 4
