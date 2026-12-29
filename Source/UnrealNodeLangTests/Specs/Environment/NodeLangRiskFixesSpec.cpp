// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "Misc/AutomationTest.h"
#if WITH_AUTOMATION_TESTS
#include "CQTest.h"

#include "NodeLangExprCompiler.h"
#include "NodeLangVersion.h"

#include "Async/ParallelFor.h"
#include "Math/RandomStream.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

NODELANG_REQUIRE_API(2, 3);  // NodeLangEvaluateUnchecked, result type checks, IsSet in cooked data

// Regressions once found in a risk review: R7 (FName case), R10 (evaluation contract), R25 (PostSerialize race), corrupt compact
// data (half-read expressions, byte-level fuzz) and character spans.
namespace FNodeLangRiskFixesSpecPrivate
{
	const FNodeLangTypeDesc Num = FNodeLangTypeDesc::Of(ENodeLangExprType::Number);
	const FNodeLangTypeDesc Bool = FNodeLangTypeDesc::Of(ENodeLangExprType::Bool);

	/** speed (number), Falling (bool), State (enum Mode {Idle, Running}), Label (string); Dist(number) -> number. */
	struct FWorld
	{
		FNodeLangEnvironment Env;
		FWorld()
		{
			// The declared spellings differ in case from what the expressions below write, as a cooked game may return them.
			Env.AddName(TEXT("speed"), Num, false);
			Env.AddName(TEXT("Falling"), Bool, false);
			const FName Mode[] = { TEXT("Idle"), TEXT("Running") };
			const int32 ModeId = Env.AddEnum(TEXT("Mode"), Mode);
			Env.AddName(TEXT("State"), FNodeLangTypeDesc::OfEnum(ModeId), false);
			Env.AddName(TEXT("Label"), FNodeLangTypeDesc::Of(ENodeLangExprType::String), false);
			const FNodeLangTypeDesc One[] = { Num };
			Env.AddFunction(TEXT("Dist"), One, Num);
		}
	};

	struct FAbsCallee final : INodeLangExprCallee
	{
		int32 Calls = 0;
		virtual bool Call(int32 FunctionId, TConstArrayView<FNodeLangExprValue> Args, TConstArrayView<FString>, TConstArrayView<TWeakObjectPtr<UObject>>, FNodeLangExprValue& Out) override
		{
			++Calls;
			if (FunctionId != 0 || Args.Num() != 1) return false;
			Out = FNodeLangExprValue();
			Out.Type = ENodeLangExprType::Number;
			Out.N = FMath::Abs(Args[0].N);
			return true;
		}
	};

	FNodeLangExprValue Number(double N) { FNodeLangExprValue V; V.Type = ENodeLangExprType::Number; V.N = N; V.Id = 0; return V; }
	FNodeLangExprValue Boolean(bool B) { FNodeLangExprValue V; V.Type = ENodeLangExprType::Bool; V.B = B; V.Id = 0; return V; }
	FNodeLangExprValue EnumValue(int32 Ordinal) { FNodeLangExprValue V; V.Type = ENodeLangExprType::Enum; V.Id = Ordinal; return V; }
	FNodeLangExprValue Text(int32 Id) { FNodeLangExprValue V; V.Type = ENodeLangExprType::String; V.Id = Id; return V; }

	TArray<uint8> Save(const FNodeLangExpr& Expr)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes);
		FNodeLangExpr::StaticStruct()->SerializeItem(Writer, const_cast<FNodeLangExpr*>(&Expr), nullptr);
		return Bytes;
	}

	/** Loads Bytes; false when the archive reported an error. */
	bool Load(const TArray<uint8>& Bytes, FNodeLangExpr& Out)
	{
		FMemoryReader Reader(Bytes);
		FNodeLangExpr::StaticStruct()->SerializeItem(Reader, &Out, nullptr);
		return !Reader.IsError();
	}

	bool IsEmpty(const FNodeLangExpr& E)
	{
		return !E.IsSet() && !E.IsValid() && E.Ops.IsEmpty() && E.Constants.IsEmpty() && E.Strings.IsEmpty() && E.Source.IsEmpty() && E.MaxStack == 0
			&& E.BytecodeVersion == 0 && E.EnvironmentHash == 0;
	}
}

TEST_CLASS_WITH_FLAGS(FNodeLangRiskFixesSpec, "NodeLang.Environment.RiskFixes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	/** Input declared `speed`, condition `Speed > 1` compiles and evaluates; enum values and functions likewise. */
	TEST_METHOD(NamesMatchIgnoringCase)
	{
		using namespace FNodeLangRiskFixesSpecPrivate;
		FWorld W;
		ASSERT_THAT(IsTrue(W.Env.IsCaseInsensitiveNames(), TEXT("on by default")));
		ASSERT_THAT(IsFalse(W.Env.HasErrors()));
		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		ASSERT_THAT(IsTrue(NodeLangCompileExpr(TEXT("Speed > 1"), W.Env, Expr, Diags), *(Diags.Num() ? Diags[0].Message : FString())));
		const FNodeLangExprValue Slots[] = { Number(2), Boolean(false), EnumValue(0), Text(INDEX_NONE) };
		TArray<FNodeLangExprValue> Stack; Stack.SetNum(Expr.MaxStack);
		FNodeLangEvalContext Context; Context.Slots = Slots; Context.Stack = Stack;
		FNodeLangExprValue Out; int32 Offset = 0;
		ASSERT_THAT(IsTrue(NodeLangEvaluate(Expr, W.Env, Context, Out, Offset) == ENodeLangEvalStatus::Ok && Out.Type == ENodeLangExprType::Bool && Out.B));

		FNodeLangExpr All;
		ASSERT_THAT(IsTrue(NodeLangCompileExpr(TEXT("SPEED > 1 and not falling and state == running and dist(-Speed) >= 2"), W.Env, All, Diags), *(Diags.Num() ? Diags[0].Message : FString())));
		const FNodeLangExprValue Running[] = { Number(2), Boolean(false), EnumValue(1), Text(INDEX_NONE) };
		Stack.SetNum(All.MaxStack);
		FAbsCallee Callee;
		Context.Slots = Running; Context.Stack = Stack; Context.Callee = &Callee;
		ASSERT_THAT(IsTrue(NodeLangEvaluate(All, W.Env, Context, Out, Offset) == ENodeLangEvalStatus::Ok && Out.B));
		ASSERT_THAT(AreEqual(1, Callee.Calls));

		// The option is lookup only: the hash and the compiled program are the same either way.
		const uint64 Hash = W.Env.GetHash();
		W.Env.SetCaseInsensitiveNames(false);
		ASSERT_THAT(IsTrue(W.Env.GetHash() == Hash));
		Diags.Reset();
		FNodeLangExpr Strict;
		ASSERT_THAT(IsFalse(NodeLangCompileExpr(TEXT("Speed > 1"), W.Env, Strict, Diags)));
		ASSERT_THAT(IsTrue(Diags.Num() == 1 && Diags[0].Code == 8, TEXT("exact matching reports NLX0008")));
		ASSERT_THAT(IsTrue(NodeLangCompileExpr(TEXT("speed > 1"), W.Env, Strict, Diags)));
		ASSERT_THAT(IsTrue(Strict.Ops.Num() == Expr.Ops.Num() && Strict.EnvironmentHash == Expr.EnvironmentHash));
		for (int32 I = 0; I < Strict.Ops.Num(); ++I) ASSERT_THAT(IsTrue(Strict.Ops[I].Code == Expr.Ops[I].Code && Strict.Ops[I].A == Expr.Ops[I].A && Strict.Ops[I].B == Expr.Ops[I].B));
	}

	/** Declarations that differ only in case are one identity, as FName sees them. */
	TEST_METHOD(CaseOnlyDeclarationsAreDuplicates)
	{
		using namespace FNodeLangRiskFixesSpecPrivate;
		FWorld W;
		ASSERT_THAT(AreEqual(INDEX_NONE, W.Env.AddName(TEXT("SPEED"), Num, false)));
		const FName Values[] = { TEXT("A") };
		ASSERT_THAT(AreEqual(INDEX_NONE, W.Env.AddEnum(TEXT("mode"), Values)));
		const FName CaseTwice[] = { TEXT("Idle"), TEXT("IDLE") };
		ASSERT_THAT(AreEqual(INDEX_NONE, W.Env.AddEnum(TEXT("Other"), CaseTwice)));
		// `dist` is another spelling of `Dist`: same parameters -> reported, and every call is ambiguous (NLX0013).
		const FNodeLangTypeDesc One[] = { Num };
		ASSERT_THAT(AreEqual(1, W.Env.AddFunction(TEXT("dist"), One, Num)));
		ASSERT_THAT(AreEqual(4, W.Env.GetErrors().Num()));
		ASSERT_THAT(IsTrue(W.Env.GetErrors()[3].Contains(TEXT("same parameters"))));
		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		ASSERT_THAT(IsFalse(NodeLangCompileExpr(TEXT("Dist(1) > 0"), W.Env, Expr, Diags)));
		ASSERT_THAT(AreEqual(13, Diags[0].Code));
	}

	/** The environment overload checks the program against the environment the host evaluates with now. */
	TEST_METHOD(EvaluateTakesTheEnvironment)
	{
		using namespace FNodeLangRiskFixesSpecPrivate;
		FWorld Old;
		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		ASSERT_THAT(IsTrue(NodeLangCompileExpr(TEXT("Dist(speed) > 1"), Old.Env, Expr, Diags)));

		// The provider changed: a new function before Dist shifts its id.
		FNodeLangEnvironment Current;
		Current.AddName(TEXT("speed"), Num, false);
		const FNodeLangTypeDesc One[] = { Num };
		Current.AddFunction(TEXT("Other"), One, Num);
		Current.AddFunction(TEXT("Dist"), One, Num);

		const FNodeLangExprValue Slots[] = { Number(-3) };
		TArray<FNodeLangExprValue> Stack; Stack.SetNum(Expr.MaxStack);
		FAbsCallee Callee;
		FNodeLangEvalContext Context; Context.Slots = Slots; Context.Stack = Stack; Context.Callee = &Callee;
		FNodeLangExprValue Out; int32 Offset = 0;

		// The misuse the old signature allows: the program's own hash passes its own check.
		Context.EnvironmentHash = Expr.EnvironmentHash;
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Expr, Context, Out, Offset) == ENodeLangEvalStatus::Ok));
		// The environment overload ignores Context.EnvironmentHash and rejects the stale program.
		ASSERT_THAT(IsTrue(NodeLangEvaluate(Expr, Current, Context, Out, Offset) == ENodeLangEvalStatus::BadProgram));
		ASSERT_THAT(IsTrue(NodeLangEvaluate(Expr, Old.Env, Context, Out, Offset) == ENodeLangEvalStatus::Ok && Out.B));
		// The old signature with the current hash is equivalent.
		Context.EnvironmentHash = Current.GetHash();
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Expr, Context, Out, Offset) == ENodeLangEvalStatus::BadProgram));

		// A call to an id the environment does not declare never reaches the callee.
		FNodeLangExpr Forged = Expr;
		for (FNodeLangExprOp& Op : Forged.Ops) if (Op.Code == 2 /* call */) Op.A = 7;
		const int32 CallsBefore = Callee.Calls;
		ASSERT_THAT(IsTrue(NodeLangEvaluate(Forged, Old.Env, Context, Out, Offset) == ENodeLangEvalStatus::CallFailed));
		ASSERT_THAT(AreEqual(CallsBefore, Callee.Calls));
	}

	/** A name NLX cannot write is kept (slot order, hash) and reported as a warning, not an error. */
	TEST_METHOD(NonNlxNamesWarn)
	{
		FNodeLangEnvironment Env;
		const FNodeLangTypeDesc Bool = FNodeLangTypeDesc::Of(ENodeLangExprType::Bool);
		ASSERT_THAT(AreEqual(0, Env.AddName(TEXT("speed_2"), Bool, false)));
		ASSERT_THAT(AreEqual(1, Env.AddName(TEXT("$fact.sub"), Bool, false)));
		ASSERT_THAT(AreEqual(0, Env.GetWarnings().Num()));
		ASSERT_THAT(AreEqual(2, Env.AddName(TEXT("is-falling"), Bool, false)));
		ASSERT_THAT(AreEqual(3, Env.AddName(TEXT("2nd"), Bool, false)));
		ASSERT_THAT(AreEqual(4, Env.AddName(TEXT("a."), Bool, false)));
		ASSERT_THAT(AreEqual(3, Env.GetWarnings().Num()));
		ASSERT_THAT(IsTrue(Env.GetWarnings()[0].Contains(TEXT("is-falling"))));
		ASSERT_THAT(IsFalse(Env.HasErrors()));
	}

	/** Text without a program is IsSet in the editor and in cooked data alike (Source itself is not cooked). */
	TEST_METHOD(IsSetSurvivesCooking)
	{
		using namespace FNodeLangRiskFixesSpecPrivate;
		FNodeLangExpr Written;
		Written.Source = TEXT("speed >");  // written, never compiled (a failed import, a legacy or hand-made asset)
		ASSERT_THAT(IsTrue(Written.IsSet() && !Written.IsValid()));
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes);
		Writer.SetFilterEditorOnly(true);  // what cooking writes
		FNodeLangExpr::StaticStruct()->SerializeItem(Writer, &Written, nullptr);
		FNodeLangExpr Cooked;
		ASSERT_THAT(IsTrue(Load(Bytes, Cooked)));
		ASSERT_THAT(IsTrue(Cooked.Source.IsEmpty(), TEXT("the text is editor data")));
		ASSERT_THAT(IsTrue(Cooked.IsSet(), TEXT("but the expression is still written")));
		ASSERT_THAT(IsFalse(Cooked.IsValid()));
		// and an empty expression stays empty
		FNodeLangExpr Empty, EmptyBack;
		ASSERT_THAT(IsTrue(Load(Save(Empty), EmptyBack) && !EmptyBack.IsSet()));
		// a re-save of the cooked copy keeps the bit
		FNodeLangExpr Again;
		ASSERT_THAT(IsTrue(Load(Save(Cooked), Again) && Again.IsSet()));
	}

	/** A callee value of another type than the declared result, or a program value of another type than
	 *  ResultType, is an error status instead of Ok with a foreign value. */
	TEST_METHOD(EvaluateChecksResultTypes)
	{
		using namespace FNodeLangRiskFixesSpecPrivate;
		FWorld W;
		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		ASSERT_THAT(IsTrue(NodeLangCompileExpr(TEXT("Dist(speed) > 1"), W.Env, Expr, Diags)));
		struct FWrongCallee final : INodeLangExprCallee
		{
			virtual bool Call(int32, TConstArrayView<FNodeLangExprValue>, TConstArrayView<FString>, TConstArrayView<TWeakObjectPtr<UObject>>, FNodeLangExprValue& Out) override
			{
				Out = FNodeLangExprValue(); Out.Type = ENodeLangExprType::Bool; Out.B = true;  // Dist is declared -> number
				return true;
			}
		} Wrong;
		const FNodeLangExprValue Slots[] = { Number(-3), Boolean(false), EnumValue(0), Text(INDEX_NONE) };
		TArray<FNodeLangExprValue> Stack; Stack.SetNum(Expr.MaxStack);
		FNodeLangEvalContext Context; Context.Slots = Slots; Context.Stack = Stack; Context.Callee = &Wrong;
		FNodeLangExprValue Out; int32 Offset = 0;
		ASSERT_THAT(IsTrue(NodeLangEvaluate(Expr, W.Env, Context, Out, Offset) == ENodeLangEvalStatus::CallFailed));

		// A bool program whose value is a number (the callee result at the root, unchecked path): BadProgram.
		FNodeLangExpr Root;
		ASSERT_THAT(IsTrue(NodeLangCompileExpr(TEXT("Dist(speed)"), W.Env, Root, Diags)));
		ASSERT_THAT(IsTrue(Root.ResultType == ENodeLangExprType::Number));
		Root.ResultType = ENodeLangExprType::Bool;  // what a consumer expecting a condition would hold
		FAbsCallee Abs;
		Stack.SetNum(Root.MaxStack);
		Context.Stack = Stack; Context.Callee = &Abs; Context.EnvironmentHash = W.Env.GetHash();
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Root, Context, Out, Offset) == ENodeLangEvalStatus::BadProgram));
		Root.ResultType = ENodeLangExprType::Number;
		ASSERT_THAT(IsTrue(NodeLangEvaluate(Root, W.Env, Context, Out, Offset) == ENodeLangEvalStatus::Ok && Out.Type == ENodeLangExprType::Number && Out.N == 3));
	}

	/** A load that hits a bad count, MaxStack or type leaves an empty expression and the archive error. */
	TEST_METHOD(CorruptLoadIsNeverHalfRead)
	{
		using namespace FNodeLangRiskFixesSpecPrivate;
		FWorld W;
		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		ASSERT_THAT(IsTrue(NodeLangCompileExpr(TEXT("Label == 'go' and speed in [1, 2, 3]"), W.Env, Expr, Diags)));
		const TArray<uint8> Good = Save(Expr);
		FNodeLangExpr Back;
		ASSERT_THAT(IsTrue(Load(Good, Back) && Back.IsCompatible(W.Env.GetHash()) && Back.Strings.Num() == 1));

		// Layout: flags(1) version(4) hash(8) result(1) optional(1) max stack(4) = 19, op count(4), ops (15 each with spans),
		// constant count(4), constants, string count(4), strings, source.
		constexpr int32 MaxStackAt = 15, OpCountAt = 19;
		const int32 ConstantCountAt = OpCountAt + 4 + Expr.Ops.Num() * 15;
		int32 StringCountAt = ConstantCountAt + 4;
		for (const FNodeLangExprValue& C : Expr.Constants) StringCountAt += 1 + (C.Type == ENodeLangExprType::Number ? 8 : C.Type == ENodeLangExprType::Bool ? 1 : 4);
		int32 Check = 0;
		FMemory::Memcpy(&Check, Good.GetData() + StringCountAt, 4);
		ASSERT_THAT(AreEqual(1, Check, TEXT("layout as documented")));

		struct FPatch { int32 At; int32 Value; const TCHAR* What; };
		const FPatch Patches[] = {
			{ MaxStackAt, -1, TEXT("negative max stack") }, { MaxStackAt, 0x7FFFFFF0, TEXT("huge max stack") },
			{ OpCountAt, -5, TEXT("negative op count") }, { OpCountAt, 100000, TEXT("op count past the end") },
			{ ConstantCountAt, -1, TEXT("negative constant count") }, { ConstantCountAt, 0x00FFFFFF, TEXT("constant count past the end") },
			{ StringCountAt, 0x7FFFFFFF, TEXT("huge string count") }, { StringCountAt, 3, TEXT("string count past the end") },
			{ StringCountAt + 4, 0x40000000, TEXT("huge string length") }, { StringCountAt + 4, MIN_int32, TEXT("MIN_int32 string length") },
		};
		for (const FPatch& P : Patches)
		{
			TArray<uint8> Bytes = Good;
			FMemory::Memcpy(Bytes.GetData() + P.At, &P.Value, 4);
			FNodeLangExpr Half = Expr;  // filled: a failed load must reset it
			ASSERT_THAT(IsFalse(Load(Bytes, Half), P.What));
			ASSERT_THAT(IsTrue(IsEmpty(Half), P.What));
		}
		{
			TArray<uint8> Bytes = Good;
			Bytes[OpCountAt + 4 + Expr.Ops.Num() * 15 + 4] = 200;  // first constant: unknown type byte
			FNodeLangExpr Half = Expr;
			ASSERT_THAT(IsFalse(Load(Bytes, Half)));
			ASSERT_THAT(IsTrue(IsEmpty(Half), TEXT("unknown constant type")));
		}
		// Every truncation fails the same way.
		for (int32 Len = 0; Len < Good.Num(); ++Len)
		{
			TArray<uint8> Bytes(Good.GetData(), Len);
			FNodeLangExpr Half = Expr;
			const bool bLoaded = Load(Bytes, Half);
			ASSERT_THAT(IsTrue(!bLoaded && IsEmpty(Half), *FString::Printf(TEXT("truncated to %d of %d bytes"), Len, Good.Num())));
		}
	}

	/** Byte-level mutation fuzz of the compact form: a mutated program either fails to load (empty) or evaluates to a
	 *  status; it never crashes, never asks for an absurd stack and never calls an undeclared function. */
	TEST_METHOD(MutatedBytesNeverCrash)
	{
		using namespace FNodeLangRiskFixesSpecPrivate;
		FWorld W;
		const TCHAR* Sources[] = {
			TEXT("Speed > 1 and not Falling"), TEXT("Dist(speed - 3) in 1..5 or State == Running"), TEXT("Label == 'go' and speed in [1, 2, 3]"),
			TEXT("(speed * 2 + 1) % 3 != 0"),
		};
		FRandomStream Rng(1717);
		int32 Loaded = 0, Rejected = 0, Ok = 0;
		for (const TCHAR* Src : Sources)
		{
			FNodeLangExpr Expr;
			TArray<FNodeLangExprDiagnostic> Diags;
			ASSERT_THAT(IsTrue(NodeLangCompileExpr(Src, W.Env, Expr, Diags), Src));
			const TArray<uint8> Good = Save(Expr);
			for (int32 It = 0; It < 2000; ++It)
			{
				TArray<uint8> Bytes = Good;
				for (int32 E = 0, N = 1 + Rng.RandHelper(4); E < N && Bytes.Num() > 0; ++E)
				{
					const int32 At = Rng.RandHelper(Bytes.Num());
					switch (Rng.RandHelper(4))
					{
					case 0: Bytes[At] = static_cast<uint8>(Rng.RandHelper(256)); break;
					case 1: Bytes[At] ^= static_cast<uint8>(1 << Rng.RandHelper(8)); break;
					case 2: Bytes.SetNum(At); break;
					default: Bytes.Insert(static_cast<uint8>(Rng.RandHelper(256)), At); break;
					}
				}
				FNodeLangExpr Back;
				if (!Load(Bytes, Back))
				{
					++Rejected;
					if (!IsEmpty(Back)) { ASSERT_THAT(IsTrue(false, *FString::Printf(TEXT("%s: iteration %d left a half-read expression"), Src, It))); }
					continue;
				}
				++Loaded;
				ASSERT_THAT(IsTrue(Back.MaxStack >= 0 && Back.MaxStack <= 0xFFFF));
				TArray<FNodeLangExprValue> Stack; Stack.SetNum(Back.MaxStack);
				const FNodeLangExprValue Slots[] = { Number(2), Boolean(true), EnumValue(1), Text(0) };
				FAbsCallee Callee;
				FNodeLangEvalContext Context; Context.Slots = Slots; Context.Stack = Stack; Context.Callee = &Callee;
				FNodeLangExprValue Out; int32 Offset = 0;
				Ok += NodeLangEvaluate(Back, W.Env, Context, Out, Offset) == ENodeLangEvalStatus::Ok;
			}
		}
		AddInfo(FString::Printf(TEXT("byte fuzz: %d loaded (%d evaluated ok), %d rejected"), Loaded, Ok, Rejected));
		ASSERT_THAT(IsTrue(Rejected > 0 && Loaded > 0));
	}

	/** PostSerialize warns about another bytecode version from many loading threads at once without a data race. */
	TEST_METHOD(OldBytecodeWarningIsThreadSafe)
	{
		using namespace FNodeLangRiskFixesSpecPrivate;
		TestRunner->AddExpectedMessagePlain(TEXT("NLX program with bytecode version"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		FWorld W;
		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		ASSERT_THAT(IsTrue(NodeLangCompileExpr(TEXT("Speed > 1"), W.Env, Expr, Diags)));
		Expr.BytecodeVersion = 99;
		const TArray<uint8> Bytes = Save(Expr);
		std::atomic<int32> Loaded{ 0 };
		struct FNamedReader final : FMemoryReader
		{
			FString Name;
			FNamedReader(const TArray<uint8>& InBytes, FString InName) : FMemoryReader(InBytes), Name(MoveTemp(InName)) {}
			virtual FString GetArchiveName() const override { return Name; }
		};
		ParallelFor(256, [&](int32 Index)
		{
			FNamedReader Reader(Bytes, FString::Printf(TEXT("archive_%d"), Index % 7));  // several "packages" interleaved
			FNodeLangExpr Back;
			FNodeLangExpr::StaticStruct()->SerializeItem(Reader, &Back, nullptr);
			if (!Reader.IsError() && Back.BytecodeVersion == 99 && !Back.IsValid()) Loaded.fetch_add(1);
		});
		ASSERT_THAT(AreEqual(256, Loaded.load()));
	}

	/** Diagnostic and node spans in TCHARs next to the UTF-8 byte spans. */
	TEST_METHOD(CharacterSpans)
	{
		using namespace FNodeLangRiskFixesSpecPrivate;
		FWorld W;
		// "привет" is 6 TCHARs and 12 UTF-8 bytes; the emoji is 2 TCHARs (a surrogate pair) and 4 bytes.
		const FString Source = FString(TEXT("Label == '")) + TEXT("привет") + TEXT("\U0001F600") + TEXT("' and Spead > 1");
		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		ASSERT_THAT(IsFalse(NodeLangCompileExpr(Source, W.Env, Expr, Diags)));
		ASSERT_THAT(AreEqual(1, Diags.Num()));
		const int32 Char = Source.Find(TEXT("Spead"));
		ASSERT_THAT(AreEqual(Char, Diags[0].CharOffset));
		ASSERT_THAT(AreEqual(5, Diags[0].CharLength));
		ASSERT_THAT(AreEqual(Char + 6 + 2, Diags[0].Offset, TEXT("bytes: 6 extra for the Cyrillic, 2 for the emoji")));

		FNodeLangExprTree Tree;
		const FString Ok = Source.Replace(TEXT("Spead"), TEXT("speed"));
		ASSERT_THAT(IsTrue(NodeLangParseExprTree(Ok, W.Env, Tree, Diags)));
		for (const FNodeLangExprNode& N : Tree.Nodes)
		{
			ASSERT_THAT(IsTrue(Ok.Mid(N.CharOffset, N.CharLength).Len() == N.CharLength && N.CharOffset + N.CharLength <= Ok.Len()));
			if (N.Kind == ENodeLangExprNodeKind::Name && N.Text == TEXT("speed")) ASSERT_THAT(AreEqual(FString(TEXT("speed")), Ok.Mid(N.CharOffset, N.CharLength)));
		}
		ASSERT_THAT(AreEqual(Ok, Ok.Mid(Tree.Nodes[Tree.Root].CharOffset, Tree.Nodes[Tree.Root].CharLength)));
	}
};
#endif
