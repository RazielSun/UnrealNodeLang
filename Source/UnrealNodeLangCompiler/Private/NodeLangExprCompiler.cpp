// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "NodeLangExprCompiler.h"

THIRD_PARTY_INCLUDES_START
#include "nodelang/nlx.hpp"
THIRD_PARTY_INCLUDES_END

#include <string>

namespace NodeLangExprCompilerPrivate
{
	namespace nx = NODELANG_NAMESPACE::nlx;

	std::string Utf8(FStringView S)
	{
		const FTCHARToUTF8 Conv(S.GetData(), S.Len());
		return std::string(Conv.Get(), static_cast<size_t>(Conv.Length()));
	}

	FString FromUtf8(const std::string& S)
	{
		const FUTF8ToTCHAR Conv(S.data(), static_cast<int32>(S.size()));
		return FString(Conv.Length(), Conv.Get());
	}

	const nx::environment& LibEnv(const FNodeLangEnvironment& Env)
	{
		return *static_cast<const nx::environment*>(FNodeLangEnvironmentAccess::GetLibraryEnvironment(Env));
	}

	/** UTF-8 byte offset -> TCHAR index of Src, for every offset 0..UTF-8 length (inclusive). Each code point is converted
	 *  alone with the same converter Utf8() uses, so the byte counts agree with the text the library saw. */
	struct FCharMap
	{
		TArray<int32, TInlineAllocator<128>> CharAt;

		explicit FCharMap(FStringView Src)
		{
			for (int32 I = 0; I < Src.Len();)
			{
				const int32 Units = (StringConv::IsHighSurrogate(Src[I]) && I + 1 < Src.Len() && StringConv::IsLowSurrogate(Src[I + 1])) ? 2 : 1;
				const FTCHARToUTF8 Conv(Src.GetData() + I, Units);
				for (int32 B = 0; B < FMath::Max(1, Conv.Length()); ++B) CharAt.Add(I);
				I += Units;
			}
			CharAt.Add(Src.Len());
		}

		int32 At(int32 ByteOffset) const { return CharAt[FMath::Clamp(ByteOffset, 0, CharAt.Num() - 1)]; }
	};

	void AddDiagnostics(const std::vector<nx::diagnostic>& Diags, const FCharMap& Map, TArray<FNodeLangExprDiagnostic>& OutDiags)
	{
		for (const nx::diagnostic& D : Diags)
		{
			FNodeLangExprDiagnostic R;
			R.Code = D.code;
			R.Offset = static_cast<int32>(D.where.offset);
			R.Length = static_cast<int32>(D.where.length);
			R.Message = FromUtf8(D.message);
			R.CharOffset = Map.At(R.Offset);
			R.CharLength = Map.At(R.Offset + R.Length) - R.CharOffset;
			OutDiags.Add(MoveTemp(R));
		}
	}
}

using namespace NodeLangExprCompilerPrivate;

bool NodeLangCompileExpr(FStringView InSrc, const FNodeLangEnvironment& Env, FNodeLangExpr& Out, TArray<FNodeLangExprDiagnostic>& OutDiags)
{
	// Own the text before resetting Out: a caller may recompile from Out.Source, and the reset frees what InSrc views.
	const FString SrcText(InSrc);
	const FStringView Src(SrcText);
	Out = FNodeLangExpr();
	const nx::environment& Lib = LibEnv(Env);
	const std::string Text = Utf8(Src);
	nx::ast Ast;
	nx::program Prog;
	std::vector<nx::diagnostic> Diags;
	// Wave 4: the program's hash is the wrapper's cached GetHash() below, so the library need not build the canonical text
	const uint64 Hash = Env.GetHash();
	const bool bOk = nx::parse_and_check(Text, Lib, Ast, Diags) && nx::compile(Ast, Lib, Hash, Prog, Diags);
	if (!Diags.empty()) AddDiagnostics(Diags, FCharMap(Src), OutDiags);
	if (!bOk) return false;

	Out.BytecodeVersion = Prog.version;
	// The wrapper's case-folded identity (FNodeLangEnvironment::GetHash), not the library's case-sensitive one: assets
	// compare it with an environment rebuilt from FNames at runtime.
	Out.EnvironmentHash = Hash;
	Out.ResultType = static_cast<ENodeLangExprType>(Prog.result.kind);
	Out.bResultOptional = Prog.result.optional;
	Out.MaxStack = Prog.max_stack;
	Out.Source = FString(Src);
	Out.Ops.Reserve(static_cast<int32>(Prog.ops.size()));
	for (const nx::op& O : Prog.ops)
	{
		FNodeLangExprOp& R = Out.Ops.AddDefaulted_GetRef();
		R.Code = O.code; R.A = O.a; R.B = O.b;
		R.SpanOffset = static_cast<int32>(O.where.offset); R.SpanLength = static_cast<int32>(O.where.length);
	}
	for (const nx::value& V : Prog.constants)
	{
		FNodeLangExprValue& R = Out.Constants.AddDefaulted_GetRef();
		R.Type = static_cast<ENodeLangExprType>(V.kind); R.B = V.b; R.N = V.n; R.Id = static_cast<int32>(V.id);
	}
	for (const std::string& S : Prog.strings) Out.Strings.Add(FromUtf8(S));
	return true;
}

bool NodeLangParseExprTree(FStringView Src, const FNodeLangEnvironment& Env, FNodeLangExprTree& Out, TArray<FNodeLangExprDiagnostic>& OutDiags)
{
	static_assert(static_cast<uint8>(ENodeLangExprNodeKind::List) == static_cast<uint8>(nx::node_kind::list)
		&& static_cast<uint8>(ENodeLangExprNodeKind::And) == static_cast<uint8>(nx::node_kind::and_)
		&& static_cast<uint8>(ENodeLangExprNodeKind::Eq) == static_cast<uint8>(nx::node_kind::eq), "node kind order");
	Out = FNodeLangExprTree();
	const std::string Text = Utf8(Src);
	nx::ast Ast;
	std::vector<nx::diagnostic> Diags;
	const bool bOk = nx::parse_and_check(Text, LibEnv(Env), Ast, Diags);
	const FCharMap Map(Src);
	AddDiagnostics(Diags, Map, OutDiags);
	if (!bOk) return false;
	Out.Nodes.Reserve(static_cast<int32>(Ast.nodes.size()));
	for (const nx::ast_node& N : Ast.nodes)
	{
		FNodeLangExprNode& R = Out.Nodes.AddDefaulted_GetRef();
		R.Kind = static_cast<ENodeLangExprNodeKind>(N.kind);
		R.Type = static_cast<ENodeLangExprType>(N.t.kind);
		R.bOptional = N.t.optional;
		R.Text = FromUtf8(N.text);
		R.Number = N.number;
		R.bBool = N.boolean;
		R.Index = N.index;
		R.Offset = static_cast<int32>(N.where.offset);
		R.Length = static_cast<int32>(N.where.length);
		R.CharOffset = Map.At(R.Offset);
		R.CharLength = Map.At(R.Offset + R.Length) - R.CharOffset;
		for (const int32_t Kid : N.kids) R.Kids.Add(Kid);
	}
	Out.Root = Ast.root;
	return true;
}

FString NodeLangFormatExpr(FStringView Src, const FNodeLangEnvironment& Env)
{
	return FromUtf8(nx::format_expression(Utf8(Src), LibEnv(Env)));
}

FNodeLangExprLocation NodeLangLocateExprInArg(const FNodeLangValue& QuotedArg, int32 Utf8Offset)
{
	FNodeLangExprLocation L;
	L.Line = QuotedArg.Line;
	L.ByteColumn = QuotedArg.ByteColumn + 1 + FMath::Max(0, Utf8Offset);
	return L;
}

FNodeLangExprLocation NodeLangLocateExprInBody(const FNodeLangDocument& Doc, const FNodeLangBody& Body, int32 BodyRelativeLine, int32 Utf8Offset)
{
	FNodeLangExprLocation L;
	L.Line = Doc.LineMap.FileLineForBodyLine(Body, BodyRelativeLine);
	L.ByteColumn = 1 + Body.Indent + FMath::Max(0, Utf8Offset);  // the body text is dedented by the closing fence
	return L;
}
