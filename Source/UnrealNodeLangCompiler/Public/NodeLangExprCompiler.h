// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"

#include "NodeLangDocument.h"
#include "NodeLangExpr.h"

// NLX, the compiler half (UnrealNodeLangCompiler module): parse, type-check and compile expression strings into FNodeLangExpr
// programs for the runtime module, plus the typed tree, the formatter and file locations of expression spans.

/** Spans: Offset/Length count UTF-8 bytes of the expression (the library's unit, what NodeLangLocateExprIn* and the
 *  `check --json` output use). CharOffset/CharLength (API 2.2) are the same span in TCHARs of the FStringView passed in,
 *  for hosts that index FString text (AniMantis condition errors, editor carets). They differ only after a non-ASCII
 *  character. */
struct FNodeLangExprDiagnostic
{
	int32 Code = 0;    // 8 is NLX0008
	int32 Offset = 0;  // UTF-8 byte offset inside the expression string
	int32 Length = 0;
	FString Message;
	int32 CharOffset = 0;  // TCHAR offset inside the expression string (API 2.2)
	int32 CharLength = 0;
};

UNREALNODELANGCOMPILER_API bool NodeLangCompileExpr(FStringView Src, const FNodeLangEnvironment& Env, FNodeLangExpr& Out, TArray<FNodeLangExprDiagnostic>& OutDiags);

/** Same order as the library's nlx::node_kind. */
enum class ENodeLangExprNodeKind : uint8
{
	Number, Boolean, String, None, Name, EnumValue, Call, Neg, Not, And, Or,
	Add, Sub, Mul, Div, Mod, Eq, Ne, Lt, Le, Gt, Ge, InList, InRange, List,
};

/** One node of a type-checked expression tree (API 1.1). For consumers that lower NLX to their own runtime instead of
 *  running the VM (AniMantis transition terms). Kids index FNodeLangExprTree::Nodes; operand order is source order:
 *  binary ops [left, right], Neg/Not [operand], InList [value, List], InRange [value, low, high], List [members...],
 *  Call [args...]. Constants are not folded here (a member such as -3 is Neg(Number 3)). */
struct FNodeLangExprNode
{
	ENodeLangExprNodeKind Kind = ENodeLangExprNodeKind::None;
	ENodeLangExprType Type = ENodeLangExprType::None;
	bool bOptional = false;
	FString Text;          // Number: raw spelling; String: unescaped; Name/Call/EnumValue: identifier
	double Number = 0;
	bool bBool = false;
	int32 Index = INDEX_NONE;  // Name: slot (= AddName order); Call: function id; EnumValue: value ordinal
	TArray<int32> Kids;
	int32 Offset = 0;      // UTF-8 byte span inside the expression string
	int32 Length = 0;
	int32 CharOffset = 0;  // the same span in TCHARs (API 2.2)
	int32 CharLength = 0;
};

struct FNodeLangExprTree
{
	TArray<FNodeLangExprNode> Nodes;
	int32 Root = INDEX_NONE;
};

/** Parses and type-checks without compiling; false (with diagnostics) when the expression is invalid in Env. */
UNREALNODELANGCOMPILER_API bool NodeLangParseExprTree(FStringView Src, const FNodeLangEnvironment& Env, FNodeLangExprTree& Out, TArray<FNodeLangExprDiagnostic>& OutDiags);

/** Canonical spacing; aliases become symbols; idempotent. A source that does not parse is returned unchanged. */
UNREALNODELANGCOMPILER_API FString NodeLangFormatExpr(FStringView Src, const FNodeLangEnvironment& Env);

/** File position of a byte offset inside an expression written as a NodeLang quoted argument. */
struct FNodeLangExprLocation
{
	int32 Line = 0;        // one-based file line
	int32 ByteColumn = 0;  // one-based UTF-8 byte column
};

/** Maps an expression span offset to file line/column for an expression held by a quoted argument. A quoted argument is one
 *  line, and the expression starts one byte after the opening quote (exact when the NodeLang string has no escapes). */
UNREALNODELANGCOMPILER_API FNodeLangExprLocation NodeLangLocateExprInArg(const FNodeLangValue& QuotedArg, int32 Utf8Offset);

/** The same for an expression that is one line of a `"""` body (one-based body-relative line). */
UNREALNODELANGCOMPILER_API FNodeLangExprLocation NodeLangLocateExprInBody(const FNodeLangDocument& Doc, const FNodeLangBody& Body, int32 BodyRelativeLine, int32 Utf8Offset);
