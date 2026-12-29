// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "Misc/AutomationTest.h"
#if WITH_AUTOMATION_TESTS
#include "CQTest.h"
#include "Support/NodeLangTestUtils.h"
#include "Support/NodeLangCountingMalloc.h"

#include "NodeLangExprCompiler.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

// Wrapper parity with the std-only library: the library's spec/nlx corpus (goldens written by nodelang_tests) is replayed
// through the Unreal wrapper and must give the same diagnostics, result type, environment hash and values.
namespace FNodeLangNLXSpecPrivate
{
	using namespace NodeLangTest;

	FString CorpusDir()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealNodeLang"));
		return Plugin.IsValid() ? Plugin->GetBaseDir() / TEXT("Source/ThirdParty/NodeLangLibrary/spec/nlx") : FString();
	}

	/** Pre-parsed fake host function (the corpus env `fake` strings), so the callee itself never allocates. */
	struct FFakeSpec
	{
		enum class EKind : uint8 { Fail, First, Abs, Sum, Const };
		EKind Kind = EKind::Fail;
		ENodeLangExprType ConstType = ENodeLangExprType::None;
		bool ConstBool = false;
		double ConstNumber = 0;
	};

	FFakeSpec ParseFake(const FString& Spec)
	{
		FFakeSpec F;
		if (Spec == TEXT("first")) F.Kind = FFakeSpec::EKind::First;
		else if (Spec == TEXT("abs")) F.Kind = FFakeSpec::EKind::Abs;
		else if (Spec == TEXT("sum")) F.Kind = FFakeSpec::EKind::Sum;
		else if (Spec.StartsWith(TEXT("const:")))
		{
			const FString V = Spec.RightChop(6);
			F.Kind = FFakeSpec::EKind::Const;
			if (V == TEXT("true") || V == TEXT("false")) { F.ConstType = ENodeLangExprType::Bool; F.ConstBool = V == TEXT("true"); }
			else if (V != TEXT("none")) { F.ConstType = ENodeLangExprType::Number; F.ConstNumber = FCString::Atod(*V); }
		}
		return F;
	}

	struct FSlotDecl { FString Name; ENodeLangExprType Type = ENodeLangExprType::None; bool bOptional = false; FString EnumName; };

	struct FTestEnv
	{
		FNodeLangEnvironment Env;
		TArray<FSlotDecl> Slots;
		TArray<TPair<FString, TArray<FString>>> Enums;
		TArray<FFakeSpec> Fakes;  // by function id
		bool bOk = false;
	};

	bool ParseType(FString Text, const FTestEnv& TestEnv, FNodeLangTypeDesc& Out, FSlotDecl* Decl = nullptr)
	{
		Out = FNodeLangTypeDesc();
		if (Text.RemoveFromEnd(TEXT("?"))) Out.bOptional = true;
		static const TPair<const TCHAR*, ENodeLangExprType> Table[] = { { TEXT("bool"), ENodeLangExprType::Bool }, { TEXT("number"), ENodeLangExprType::Number },
			{ TEXT("string"), ENodeLangExprType::String }, { TEXT("name"), ENodeLangExprType::Name }, { TEXT("ref"), ENodeLangExprType::Ref }, { TEXT("none"), ENodeLangExprType::None } };
		if (Text.StartsWith(TEXT("enum:")))
		{
			const FString EnumName = Text.RightChop(5);
			for (int32 I = 0; I < TestEnv.Enums.Num(); ++I)
				if (TestEnv.Enums[I].Key == EnumName) { Out.Type = ENodeLangExprType::Enum; Out.EnumId = I; if (Decl) Decl->EnumName = EnumName; return true; }
			return false;
		}
		for (const auto& Row : Table) if (Text == Row.Key) { Out.Type = Row.Value; return true; }
		return false;
	}

	bool LoadEnv(const FString& Dir, const FString& File, FTestEnv& Out)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *(Dir / File)) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid()) return false;
		bool bFlag = false;
		if (Root->TryGetBoolField(TEXT("dollar_names"), bFlag)) Out.Env.SetDollarNames(bFlag);
		if (Root->TryGetBoolField(TEXT("word_compare_aliases"), bFlag)) Out.Env.SetWordCompareAliases(bFlag);
		// The library corpus states its lookup rule; the Unreal default (case-insensitive, API 2.2) must not decide parity.
		bFlag = false;
		Root->TryGetBoolField(TEXT("case_insensitive_names"), bFlag);
		Out.Env.SetCaseInsensitiveNames(bFlag);
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (Root->TryGetArrayField(TEXT("enums"), List))
			for (const TSharedPtr<FJsonValue>& V : *List)
			{
				const TSharedPtr<FJsonObject> E = V->AsObject();
				TArray<FName> Values; TArray<FString> ValueText;
				for (const TSharedPtr<FJsonValue>& Item : E->GetArrayField(TEXT("values"))) { Values.Add(FName(*Item->AsString())); ValueText.Add(Item->AsString()); }
				Out.Enums.Add(TPair<FString, TArray<FString>>(E->GetStringField(TEXT("name")), ValueText));
				Out.Env.AddEnum(FName(*E->GetStringField(TEXT("name"))), Values);
			}
		if (Root->TryGetArrayField(TEXT("names"), List))
			for (const TSharedPtr<FJsonValue>& V : *List)
			{
				const TSharedPtr<FJsonObject> N = V->AsObject();
				FSlotDecl Decl; Decl.Name = N->GetStringField(TEXT("name"));
				FNodeLangTypeDesc Type;
				if (!ParseType(N->GetStringField(TEXT("type")), Out, Type, &Decl)) return false;
				Decl.Type = Type.Type; Decl.bOptional = Type.bOptional;
				Out.Slots.Add(Decl);
				Out.Env.AddName(FName(*Decl.Name), Type, false);
			}
		if (Root->TryGetArrayField(TEXT("functions"), List))
			for (const TSharedPtr<FJsonValue>& V : *List)
			{
				const TSharedPtr<FJsonObject> F = V->AsObject();
				TArray<FNodeLangFunctionParam> Params;
				for (const TSharedPtr<FJsonValue>& P : F->GetArrayField(TEXT("params")))
				{
					FNodeLangFunctionParam Param;
					if (P->Type == EJson::String) { if (!ParseType(P->AsString(), Out, Param.Type)) return false; }
					else
					{
						const TSharedPtr<FJsonObject> PO = P->AsObject();
						if (!ParseType(PO->GetStringField(TEXT("type")), Out, Param.Type)) return false;
						PO->TryGetBoolField(TEXT("literal"), Param.bLiteralString);
						PO->TryGetStringField(TEXT("required"), Param.RequiredString);
					}
					Params.Add(Param);
				}
				FNodeLangTypeDesc Result;
				if (!ParseType(F->GetStringField(TEXT("result")), Out, Result)) return false;
				const int32 Id = Out.Env.AddFunctionOverload(FName(*F->GetStringField(TEXT("name"))), Params, Result);
				if (Id != static_cast<int32>(F->GetNumberField(TEXT("id")))) return false;
				Out.Fakes.Add(ParseFake(F->GetStringField(TEXT("fake"))));
			}
		Out.bOk = true;
		return true;
	}

	struct FFakeCallee final : INodeLangExprCallee
	{
		const TArray<FFakeSpec>* Fakes = nullptr;
		virtual bool Call(int32 FunctionId, TConstArrayView<FNodeLangExprValue> Args, TConstArrayView<FString>, TConstArrayView<TWeakObjectPtr<UObject>>, FNodeLangExprValue& Out) override
		{
			Out = FNodeLangExprValue();
			if (!Fakes || !Fakes->IsValidIndex(FunctionId)) return false;
			const FFakeSpec& Spec = (*Fakes)[FunctionId];
			switch (Spec.Kind)
			{
			case FFakeSpec::EKind::First: if (Args.Num() == 0) return false; Out = Args[0]; return true;
			case FFakeSpec::EKind::Abs: if (Args.Num() == 0) return false; Out.Type = ENodeLangExprType::Number; Out.N = FMath::Abs(Args[0].N); return true;
			case FFakeSpec::EKind::Sum: Out.Type = ENodeLangExprType::Number; for (const FNodeLangExprValue& A : Args) Out.N += A.N; return true;
			case FFakeSpec::EKind::Const: Out.Type = Spec.ConstType; Out.B = Spec.ConstBool; Out.N = Spec.ConstNumber; return true;
			default: return false;
			}
		}
	};

	bool MakeSlots(const FString& Line, const FTestEnv& TestEnv, TArray<FNodeLangExprValue>& Slots)
	{
		Slots.Reset();
		for (const FSlotDecl& D : TestEnv.Slots)
		{
			FNodeLangExprValue V; V.Type = D.bOptional ? ENodeLangExprType::None : D.Type; V.Id = 0;
			Slots.Add(V);
		}
		TArray<FString> Words;
		Line.ParseIntoArrayWS(Words);
		for (const FString& Word : Words)
		{
			FString Key, Val;
			if (!Word.Split(TEXT("="), &Key, &Val)) return false;
			const int32 Index = TestEnv.Slots.IndexOfByPredicate([&](const FSlotDecl& D) { return D.Name == Key; });
			if (Index == INDEX_NONE) return false;
			const FSlotDecl& D = TestEnv.Slots[Index];
			FNodeLangExprValue V; V.Id = 0;
			if (Val == TEXT("none")) V.Type = ENodeLangExprType::None;
			else
			{
				V.Type = D.Type;
				switch (D.Type)
				{
				case ENodeLangExprType::Bool: V.B = Val == TEXT("true"); break;
				case ENodeLangExprType::Number: V.N = FCString::Atod(*Val); break;
				case ENodeLangExprType::Enum:
				{
					int32 Ordinal = INDEX_NONE;
					for (const TPair<FString, TArray<FString>>& E : TestEnv.Enums) if (E.Key == D.EnumName) Ordinal = E.Value.IndexOfByKey(Val);
					if (Ordinal == INDEX_NONE) return false;
					V.Id = Ordinal;
					break;
				}
				default: if (!Val.StartsWith(TEXT("#"))) return false; V.Id = FCString::Atoi(*Val.RightChop(1));
				}
			}
			Slots[Index] = V;
		}
		return true;
	}

	FString ValueText(const FNodeLangExprValue& V)
	{
		switch (V.Type)
		{
		case ENodeLangExprType::Bool: return V.B ? TEXT("true") : TEXT("false");
		case ENodeLangExprType::Number:
		{
			FString S;
			for (int32 P = 1; P <= 17; ++P) { S = FString::Printf(TEXT("%.*g"), P, V.N); if (FCString::Atod(*S) == V.N) break; }
			return S;
		}
		case ENodeLangExprType::String: return FString::Printf(TEXT("str#%d"), V.Id);
		case ENodeLangExprType::Name: return FString::Printf(TEXT("name#%d"), V.Id);
		case ENodeLangExprType::Enum: return FString::Printf(TEXT("enum#%d"), V.Id);
		case ENodeLangExprType::Ref: return FString::Printf(TEXT("ref#%d"), V.Id);
		default: return TEXT("none");
		}
	}

	const TCHAR* StatusName(ENodeLangEvalStatus S)
	{
		switch (S)
		{
		case ENodeLangEvalStatus::Ok: return TEXT("ok");
		case ENodeLangEvalStatus::DivZero: return TEXT("div_zero");
		case ENodeLangEvalStatus::CallFailed: return TEXT("call_failed");
		case ENodeLangEvalStatus::StackOverflow: return TEXT("stack_overflow");
		case ENodeLangEvalStatus::BadProgram: return TEXT("bad_program");
		default: return TEXT("not_finite");
		}
	}

	FString ResultTypeText(const FNodeLangExpr& E)
	{
		static const TCHAR* const Names[] = { TEXT("bool"), TEXT("number"), TEXT("string"), TEXT("name"), TEXT("enum"), TEXT("ref"), TEXT("none"), TEXT("list") };
		return FString(Names[static_cast<int32>(E.ResultType)]) + (E.bResultOptional ? TEXT("?") : TEXT(""));
	}

	struct FCase { FString Name, EnvFile, Expr; TArray<FString> SlotLines; };

	bool LoadCase(const FString& Path, FCase& Out)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path)) return false;
		Out.Name = FPaths::GetBaseFilename(Path);
		int32 Pos = 0;
		while (Pos < Text.Len() && Text[Pos] == TEXT('#'))
		{
			int32 Newline = INDEX_NONE;
			Text.FindChar(TEXT('\n'), Newline);
			Newline = Text.Find(TEXT("\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Pos);
			const FString Line = Text.Mid(Pos, Newline == INDEX_NONE ? MAX_int32 : Newline - Pos);
			if (Line.StartsWith(TEXT("#env "))) Out.EnvFile = Line.RightChop(5);
			else if (Line.StartsWith(TEXT("#slots"))) Out.SlotLines.Add(Line.Len() > 7 ? Line.RightChop(7) : FString());
			else return false;
			Pos = Newline == INDEX_NONE ? Text.Len() : Newline + 1;
		}
		Out.Expr = Text.RightChop(Pos);
		Out.Expr.RemoveFromEnd(TEXT("\n"));
		return !Out.EnvFile.IsEmpty();
	}

	/** Replays one case through the wrapper; returns an empty string on parity, otherwise the reason. */
	FString CompareCase(const FString& Dir, const FCase& Case, const FTestEnv& TestEnv)
	{
		FString GoldenText;
		TSharedPtr<FJsonObject> Golden;
		if (!FFileHelper::LoadFileToString(GoldenText, *(Dir / Case.Name + TEXT(".golden.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(GoldenText), Golden) || !Golden.IsValid())
			return Case.Name + TEXT(": golden unreadable");

		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		const bool bOk = NodeLangCompileExpr(Case.Expr, TestEnv.Env, Expr, Diags);
		if (bOk != Golden->GetBoolField(TEXT("ok"))) return Case.Name + TEXT(": outcome differs");

		if (!bOk)
		{
			const TArray<TSharedPtr<FJsonValue>>& Want = Golden->GetArrayField(TEXT("diagnostics"));
			if (Want.Num() != Diags.Num()) return Case.Name + TEXT(": diagnostic count differs");
			for (int32 I = 0; I < Want.Num(); ++I)
			{
				const TSharedPtr<FJsonObject> W = Want[I]->AsObject();
				if (FString::Printf(TEXT("NLX%04d"), Diags[I].Code) != W->GetStringField(TEXT("code"))) return Case.Name + TEXT(": diagnostic code differs");
				if (Diags[I].Offset != static_cast<int32>(W->GetNumberField(TEXT("offset"))) || Diags[I].Length != static_cast<int32>(W->GetNumberField(TEXT("length")))) return Case.Name + TEXT(": diagnostic span differs");
			}
			return FString();
		}

		if (!ResultTypeText(Expr).StartsWith(Golden->GetStringField(TEXT("result_type")).Left(4))) return Case.Name + TEXT(": result type differs");
		const TSharedPtr<FJsonObject> Program = Golden->GetObjectField(TEXT("program"));
		if (FString::Printf(TEXT("%016llx"), TestEnv.Env.GetLibraryHash()) != Program->GetStringField(TEXT("env_hash"))) return Case.Name + TEXT(": environment hash differs"); /* golden = library hash; programs carry the case-folded wrapper hash */ if (Expr.EnvironmentHash != TestEnv.Env.GetHash()) return Case.Name + TEXT(": program hash is not the wrapper hash");
		if (Expr.MaxStack != static_cast<int32>(Program->GetNumberField(TEXT("max_stack"))) || Expr.Ops.Num() != Program->GetArrayField(TEXT("ops")).Num()) return Case.Name + TEXT(": program shape differs");
		if (Expr.Strings.Num() != Program->GetArrayField(TEXT("strings")).Num()) return Case.Name + TEXT(": string table differs");

		const TArray<TSharedPtr<FJsonValue>>& Evals = Golden->GetArrayField(TEXT("evals"));
		FFakeCallee Callee; Callee.Fakes = &TestEnv.Fakes;
		for (const TSharedPtr<FJsonValue>& EvalValue : Evals)
		{
			const TSharedPtr<FJsonObject> Want = EvalValue->AsObject();
			TArray<FNodeLangExprValue> Slots;
			if (!MakeSlots(Want->GetStringField(TEXT("slots")), TestEnv, Slots)) return Case.Name + TEXT(": slots unreadable");
			TArray<FNodeLangExprValue> Stack; Stack.SetNum(Expr.MaxStack);
			FNodeLangEvalContext Context;
			Context.Slots = Slots; Context.Callee = &Callee; Context.Stack = Stack; Context.EnvironmentHash = TestEnv.Env.GetHash();
			FNodeLangExprValue Result; int32 ErrorOffset = INDEX_NONE;
			const ENodeLangEvalStatus Status = NodeLangEvaluateUnchecked(Expr, Context, Result, ErrorOffset);
			if (FString(StatusName(Status)) != Want->GetStringField(TEXT("status"))) return Case.Name + TEXT(": evaluation status differs");
			if (Status == ENodeLangEvalStatus::Ok)
			{
				if (ValueText(Result) != Want->GetStringField(TEXT("value"))) return Case.Name + TEXT(": evaluation value differs");
			}
			else if (Want->HasField(TEXT("error_span")) && ErrorOffset != static_cast<int32>(Want->GetArrayField(TEXT("error_span"))[0]->AsNumber())) return Case.Name + TEXT(": error span differs");
		}
		return FString();
	}

	bool LoadCore(FTestEnv& Out) { return LoadEnv(CorpusDir(), TEXT("env_core.json"), Out); }

	FNodeLangExpr CompileOrEmpty(const FTestEnv& TestEnv, const TCHAR* Src)
	{
		FNodeLangExpr Expr; TArray<FNodeLangExprDiagnostic> Diags;
		NodeLangCompileExpr(Src, TestEnv.Env, Expr, Diags);
		return Expr;
	}
}

TEST_CLASS_WITH_FLAGS(FNodeLangNLXSpec, "NodeLang.NLX",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	TEST_METHOD(CorpusParity)
	{
		using namespace FNodeLangNLXSpecPrivate;
		const FString Dir = CorpusDir();
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.nlx")), true, false);
		ASSERT_THAT(IsTrue(Files.Num() >= 60, TEXT("the corpus has 60 or more cases")));
		TMap<FString, TUniquePtr<FTestEnv>> Envs;
		FString Failures;
		for (const FString& File : Files)
		{
			FCase Case;
			if (!LoadCase(Dir / File, Case)) { Failures += File + TEXT(": unreadable\n"); continue; }
			if (!Envs.Contains(Case.EnvFile))
			{
				TUniquePtr<FTestEnv> Loaded = MakeUnique<FTestEnv>();
				LoadEnv(Dir, Case.EnvFile, *Loaded);
				Envs.Add(Case.EnvFile, MoveTemp(Loaded));
			}
			const FTestEnv& TestEnv = *Envs[Case.EnvFile];
			if (!TestEnv.bOk) { Failures += Case.Name + TEXT(": environment unreadable\n"); continue; }
			const FString Reason = CompareCase(Dir, Case, TestEnv);
			if (!Reason.IsEmpty()) Failures += Reason + TEXT("\n");
		}
		ASSERT_THAT(IsTrue(Failures.IsEmpty(), *Failures));
	}

	TEST_METHOD(SpanToLine)
	{
		using namespace FNodeLangNLXSpecPrivate;
		FTestEnv TestEnv;
		ASSERT_THAT(IsTrue(LoadCore(TestEnv)));
		const FString Source = TEXT("a = node()\nx = node(when: \"Falling and Fallng\")\n");
		const FParsed P = ParseText(Source);
		ASSERT_THAT(IsTrue(P.bOk && P.Doc.Decls.Num() == 2));
		const FNodeLangValue& Arg = P.Doc.Decls[1].Args[0].Value;
		FNodeLangExpr Expr; TArray<FNodeLangExprDiagnostic> Diags;
		ASSERT_THAT(IsFalse(NodeLangCompileExpr(Arg.Text, TestEnv.Env, Expr, Diags)));
		ASSERT_THAT(AreEqual(1, Diags.Num()));
		ASSERT_THAT(AreEqual(8, Diags[0].Code));
		const FNodeLangExprLocation Where = NodeLangLocateExprInArg(Arg, Diags[0].Offset);
		FString SecondLine; Source.Split(TEXT("\n"), nullptr, &SecondLine); SecondLine.RemoveFromEnd(TEXT("\n"));
		ASSERT_THAT(AreEqual(2, Where.Line));
		ASSERT_THAT(AreEqual(SecondLine.Find(TEXT("Fallng")) + 1, Where.ByteColumn));

		const FParsed Body = ParseText(TEXT("x = node() \"\"\"\n    Falling and Fallng\n    \"\"\"\n"));
		ASSERT_THAT(IsTrue(Body.bOk && Body.Doc.Decls.Num() == 1));
		FNodeLangExpr BodyExpr; TArray<FNodeLangExprDiagnostic> BodyDiags;
		const FString BodyLine = Body.Doc.Decls[0].Body.Text.Left(Body.Doc.Decls[0].Body.Text.Find(TEXT("\n")));
		ASSERT_THAT(IsFalse(NodeLangCompileExpr(BodyLine, TestEnv.Env, BodyExpr, BodyDiags)));
		const FNodeLangExprLocation InBody = NodeLangLocateExprInBody(Body.Doc, Body.Doc.Decls[0].Body, 1, BodyDiags[0].Offset);
		ASSERT_THAT(AreEqual(2, InBody.Line));
	}

	TEST_METHOD(SerializeRoundTrip)
	{
		using namespace FNodeLangNLXSpecPrivate;
		FTestEnv TestEnv;
		ASSERT_THAT(IsTrue(LoadCore(TestEnv)));
		const FNodeLangExpr Expr = CompileOrEmpty(TestEnv, TEXT("Falling and Speed > 100 and Label == 'go' and Intent in [Engage, Flee]"));
		ASSERT_THAT(IsTrue(Expr.IsCompatible(TestEnv.Env.GetHash())));

		TArray<uint8> Bytes;
		{
			FMemoryWriter Writer(Bytes);
			FNodeLangExpr::StaticStruct()->SerializeItem(Writer, const_cast<FNodeLangExpr*>(&Expr), nullptr);
		}
		FNodeLangExpr Back;
		{
			FMemoryReader Reader(Bytes);
			FNodeLangExpr::StaticStruct()->SerializeItem(Reader, &Back, nullptr);
		}
		ASSERT_THAT(IsTrue(Bytes.Num() > 0));
		ASSERT_THAT(AreEqual(Expr.BytecodeVersion, Back.BytecodeVersion));
		ASSERT_THAT(IsTrue(Expr.EnvironmentHash == Back.EnvironmentHash));
		ASSERT_THAT(AreEqual(Expr.Source, Back.Source));
		ASSERT_THAT(AreEqual(Expr.MaxStack, Back.MaxStack));
		ASSERT_THAT(AreEqual(Expr.Strings, Back.Strings));
		ASSERT_THAT(IsTrue(Expr.Ops.Num() == Back.Ops.Num() && Expr.Constants.Num() == Back.Constants.Num()));
		for (int32 I = 0; I < Expr.Ops.Num(); ++I)
			ASSERT_THAT(IsTrue(Expr.Ops[I].Code == Back.Ops[I].Code && Expr.Ops[I].A == Back.Ops[I].A && Expr.Ops[I].B == Back.Ops[I].B
				&& Expr.Ops[I].SpanOffset == Back.Ops[I].SpanOffset && Expr.Ops[I].SpanLength == Back.Ops[I].SpanLength));
		for (int32 I = 0; I < Expr.Constants.Num(); ++I)
			ASSERT_THAT(IsTrue(Expr.Constants[I].Type == Back.Constants[I].Type && Expr.Constants[I].B == Back.Constants[I].B && Expr.Constants[I].N == Back.Constants[I].N && Expr.Constants[I].Id == Back.Constants[I].Id));

		TArray<FNodeLangExprValue> Slots; ASSERT_THAT(IsTrue(MakeSlots(TEXT("Falling=true Speed=120 Label=#0 Intent=Flee"), TestEnv, Slots)));
		TArray<FNodeLangExprValue> Stack; Stack.SetNum(Expr.MaxStack);
		FNodeLangEvalContext Context; Context.Slots = Slots; Context.Stack = Stack; Context.EnvironmentHash = TestEnv.Env.GetHash();
		FNodeLangExprValue A, B; int32 OffA = 0, OffB = 0;
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Expr, Context, A, OffA) == ENodeLangEvalStatus::Ok));
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Back, Context, B, OffB) == ENodeLangEvalStatus::Ok));
		ASSERT_THAT(IsTrue(A.Type == ENodeLangExprType::Bool && B.Type == A.Type && A.B == B.B));
	}

	TEST_METHOD(RejectsBytecodeVersion)
	{
		using namespace FNodeLangNLXSpecPrivate;
		FTestEnv TestEnv;
		ASSERT_THAT(IsTrue(LoadCore(TestEnv)));
		FNodeLangExpr Expr = CompileOrEmpty(TestEnv, TEXT("Falling"));
		TArray<FNodeLangExprValue> Slots; MakeSlots(TEXT("Falling=true"), TestEnv, Slots);
		TArray<FNodeLangExprValue> Stack; Stack.SetNum(Expr.MaxStack);
		FNodeLangEvalContext Context; Context.Slots = Slots; Context.Stack = Stack; Context.EnvironmentHash = TestEnv.Env.GetHash();
		FNodeLangExprValue Out; int32 Offset = 0;
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Expr, Context, Out, Offset) == ENodeLangEvalStatus::Ok));
		Expr.BytecodeVersion += 1;
		ASSERT_THAT(IsFalse(Expr.IsValid()));
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Expr, Context, Out, Offset) == ENodeLangEvalStatus::BadProgram));
	}

	/** The compact form is a fraction of tagged properties, and assets saved as tagged properties (before API 2.0, no
	 *  NodeLang custom version in the package) still load through the engine's fallback. */
	TEST_METHOD(CompactFormAndLegacyTaggedLoad)
	{
		using namespace FNodeLangNLXSpecPrivate;
		FTestEnv TestEnv;
		ASSERT_THAT(IsTrue(LoadCore(TestEnv)));
		FNodeLangExpr Expr = CompileOrEmpty(TestEnv, TEXT("Falling and Speed > 100 and Label == 'go' and Intent in [Engage, Flee]"));
		ASSERT_THAT(IsTrue(Expr.IsCompatible(TestEnv.Env.GetHash())));
		UScriptStruct* Struct = FNodeLangExpr::StaticStruct();

		TArray<uint8> Compact;
		{ FMemoryWriter Writer(Compact); Struct->SerializeItem(Writer, &Expr, nullptr); }
		TArray<uint8> Tagged;
		{ FMemoryWriter Writer(Tagged); Struct->SerializeTaggedProperties(Writer, reinterpret_cast<uint8*>(&Expr), Struct, nullptr); }
		UE_LOG(LogTemp, Display, TEXT("FNodeLangExpr: compact %d bytes, tagged %d bytes, %d ops, %d constants"), Compact.Num(), Tagged.Num(), Expr.Ops.Num(), Expr.Constants.Num());
		ASSERT_THAT(IsTrue(Compact.Num() * 2 < Tagged.Num(), TEXT("compact form is less than half the tagged one")));

		FNodeLangExpr Legacy;
		{
			FMemoryReader Reader(Tagged);
			Reader.SetCustomVersions(FCustomVersionContainer());  // a package saved before FNodeLangCustomVersion existed
			Struct->SerializeItem(Reader, &Legacy, nullptr);
			ASSERT_THAT(IsFalse(Reader.IsError()));
		}
		ASSERT_THAT(IsTrue(Struct->CompareScriptStruct(&Expr, &Legacy, PPF_None), TEXT("the tagged fallback restores every field")));
		ASSERT_THAT(IsTrue(Legacy.IsCompatible(TestEnv.Env.GetHash())));
	}

	/** Cooked data (FilterEditorOnly) has no source text and no spans; the program still runs. */
	TEST_METHOD(CookedFormDropsSourceAndSpans)
	{
		using namespace FNodeLangNLXSpecPrivate;
		FTestEnv TestEnv;
		ASSERT_THAT(IsTrue(LoadCore(TestEnv)));
		FNodeLangExpr Expr = CompileOrEmpty(TestEnv, TEXT("Speed > 100 or Label == 'go'"));
		UScriptStruct* Struct = FNodeLangExpr::StaticStruct();
		TArray<uint8> Editor, Cooked;
		{ FMemoryWriter Writer(Editor); Struct->SerializeItem(Writer, &Expr, nullptr); }
		{ FMemoryWriter Writer(Cooked); Writer.SetFilterEditorOnly(true); Struct->SerializeItem(Writer, &Expr, nullptr); }
		ASSERT_THAT(IsTrue(Cooked.Num() < Editor.Num()));
		FNodeLangExpr Back;
		{ FMemoryReader Reader(Cooked); Reader.SetFilterEditorOnly(true); Struct->SerializeItem(Reader, &Back, nullptr); }
		ASSERT_THAT(IsTrue(Back.Source.IsEmpty()));
		ASSERT_THAT(IsTrue(Back.IsSet(), TEXT("IsSet does not depend on the source text")));
		for (const FNodeLangExprOp& Op : Back.Ops) ASSERT_THAT(IsTrue(Op.SpanOffset == 0 && Op.SpanLength == 0));

		TArray<FNodeLangExprValue> Slots; ASSERT_THAT(IsTrue(MakeSlots(TEXT("Speed=50 Label=#0"), TestEnv, Slots)));
		TArray<FNodeLangExprValue> Stack; Stack.SetNum(Expr.MaxStack);
		FNodeLangEvalContext Context; Context.Slots = Slots; Context.Stack = Stack; Context.EnvironmentHash = TestEnv.Env.GetHash();
		FNodeLangExprValue A, B; int32 OffA = 0, OffB = 0;
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Expr, Context, A, OffA) == ENodeLangEvalStatus::Ok));
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Back, Context, B, OffB) == ENodeLangEvalStatus::Ok));
		ASSERT_THAT(IsTrue(A.Type == ENodeLangExprType::Bool && B.Type == A.Type && A.B == B.B));
	}

	/** A corrupt op count fails the archive instead of allocating or crashing. */
	TEST_METHOD(CorruptCompactFormFails)
	{
		using namespace FNodeLangNLXSpecPrivate;
		FTestEnv TestEnv;
		ASSERT_THAT(IsTrue(LoadCore(TestEnv)));
		FNodeLangExpr Expr = CompileOrEmpty(TestEnv, TEXT("Falling"));
		UScriptStruct* Struct = FNodeLangExpr::StaticStruct();
		TArray<uint8> Bytes;
		{ FMemoryWriter Writer(Bytes); Struct->SerializeItem(Writer, &Expr, nullptr); }
		// flags(1) version(4) hash(8) result(1) optional(1) max stack(4), then the op count
		constexpr int32 OpCountAt = 19;
		ASSERT_THAT(IsTrue(Bytes.Num() > OpCountAt + 4));
		const int32 Huge = 0x7FFFFFFF;
		FMemory::Memcpy(Bytes.GetData() + OpCountAt, &Huge, sizeof(Huge));
		FNodeLangExpr Back;
		FMemoryReader Reader(Bytes);
		Struct->SerializeItem(Reader, &Back, nullptr);
		ASSERT_THAT(IsTrue(Reader.IsError()));
		ASSERT_THAT(IsTrue(Back.Ops.IsEmpty()));
	}

	TEST_METHOD(RejectsEnvironmentHash)
	{
		using namespace FNodeLangNLXSpecPrivate;
		FTestEnv TestEnv;
		ASSERT_THAT(IsTrue(LoadCore(TestEnv)));
		const FNodeLangExpr Expr = CompileOrEmpty(TestEnv, TEXT("Falling"));
		TArray<FNodeLangExprValue> Slots; MakeSlots(TEXT("Falling=true"), TestEnv, Slots);
		TArray<FNodeLangExprValue> Stack; Stack.SetNum(Expr.MaxStack);
		FNodeLangEvalContext Context; Context.Slots = Slots; Context.Stack = Stack; Context.EnvironmentHash = TestEnv.Env.GetHash() ^ 1ull;
		FNodeLangExprValue Out; int32 Offset = 0;
		ASSERT_THAT(IsFalse(Expr.IsCompatible(Context.EnvironmentHash)));
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Expr, Context, Out, Offset) == ENodeLangEvalStatus::BadProgram));

		// A changed environment changes the hash the program was compiled against: the old program no longer runs.
		FTestEnv Changed;
		ASSERT_THAT(IsTrue(LoadCore(Changed)));
		Changed.Env.AddName(FName(TEXT("Extra")), FNodeLangTypeDesc::Of(ENodeLangExprType::Bool), false);
		Context.EnvironmentHash = Changed.Env.GetHash();
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Expr, Context, Out, Offset) == ENodeLangEvalStatus::BadProgram));
	}

	TEST_METHOD(EnvironmentHashStable)
	{
		const FNodeLangTypeDesc Num = FNodeLangTypeDesc::Of(ENodeLangExprType::Number);
		const FNodeLangTypeDesc Bool = FNodeLangTypeDesc::Of(ENodeLangExprType::Bool);

		// Two builders fed from maps with different insertion order: sorted into one explicit order first, they agree.
		auto Build = [&](bool bReversedInsertion, bool bSwapNames, bool bChangeSignature, const TCHAR* RequiredLiteral)
		{
			TMap<FName, FNodeLangTypeDesc> Decls;
			if (bReversedInsertion) { Decls.Add(FName(TEXT("b")), Num); Decls.Add(FName(TEXT("a")), Bool); }
			else { Decls.Add(FName(TEXT("a")), Bool); Decls.Add(FName(TEXT("b")), Num); }
			TArray<FName> Keys; Decls.GetKeys(Keys);
			Keys.Sort([](const FName& L, const FName& R) { return L.ToString() < R.ToString(); });
			if (bSwapNames) Algo::Reverse(Keys);
			TUniquePtr<FNodeLangEnvironment> Env = MakeUnique<FNodeLangEnvironment>();
			for (const FName& Key : Keys) Env->AddName(Key, Decls[Key], false);
			FNodeLangFunctionParam Param;
			Param.Type = bChangeSignature ? Bool : Num;
			if (RequiredLiteral) { Param.Type = FNodeLangTypeDesc::Of(ENodeLangExprType::String); Param.bLiteralString = true; Param.RequiredString = RequiredLiteral; }
			Env->AddFunctionOverload(FName(TEXT("f")), MakeArrayView(&Param, 1), Num);
			return Env;
		};
		const TUniquePtr<FNodeLangEnvironment> Base = Build(false, false, false, nullptr);
		const TUniquePtr<FNodeLangEnvironment> Reversed = Build(true, false, false, nullptr);
		ASSERT_THAT(AreEqual(Base->GetCanonical(), Reversed->GetCanonical()));
		ASSERT_THAT(IsTrue(Base->GetHash() == Reversed->GetHash()));
		ASSERT_THAT(IsTrue(Base->GetCanonical().StartsWith(TEXT("nlx-env 1\n"))));

		// Declaration order is identity.
		ASSERT_THAT(IsTrue(Base->GetHash() != Build(false, true, false, nullptr)->GetHash()));
		ASSERT_THAT(IsTrue(Base->GetCanonical() != Build(false, true, false, nullptr)->GetCanonical()));
		// A changed signature and a changed literal constraint both change it.
		ASSERT_THAT(IsTrue(Base->GetHash() != Build(false, false, true, nullptr)->GetHash()));
		const TUniquePtr<FNodeLangEnvironment> KeyA = Build(false, false, false, TEXT("Key"));
		ASSERT_THAT(IsTrue(Base->GetHash() != KeyA->GetHash()));
		ASSERT_THAT(IsTrue(KeyA->GetHash() != Build(false, false, false, TEXT("Other"))->GetHash()));
		ASSERT_THAT(IsTrue(KeyA->GetHash() == Build(true, false, false, TEXT("Key"))->GetHash()));
	}

	TEST_METHOD(NoAllocation)
	{
		using namespace FNodeLangNLXSpecPrivate;
		FTestEnv TestEnv;
		ASSERT_THAT(IsTrue(LoadCore(TestEnv)));
		const FNodeLangExpr Expr = CompileOrEmpty(TestEnv, TEXT("Falling and Speed > 100 and fact('Key', Other) >= 1 and Intent in [Engage, Flee] and abs(Speed) in 1..500"));
		ASSERT_THAT(IsTrue(Expr.IsValid()));
		TArray<FNodeLangExprValue> Slots; ASSERT_THAT(IsTrue(MakeSlots(TEXT("Falling=true Speed=120 Intent=Flee Other=#1"), TestEnv, Slots)));
		TArray<FNodeLangExprValue> Stack; Stack.SetNum(Expr.MaxStack);
		FFakeCallee Callee; Callee.Fakes = &TestEnv.Fakes;
		FNodeLangEvalContext Context; Context.Slots = Slots; Context.Callee = &Callee; Context.Stack = Stack; Context.EnvironmentHash = TestEnv.Env.GetHash();
		FNodeLangExprValue Out; int32 Offset = 0;
		ASSERT_THAT(IsTrue(NodeLangEvaluateUnchecked(Expr, Context, Out, Offset) == ENodeLangEvalStatus::Ok && Out.B));  // warm: first call outside the window

		int32 Failures = 0;
		const bool bWindow = NodeLangTest::FNodeLangAllocWindow::Begin();
		for (int32 I = 0; I < 1000; ++I)
			if (NodeLangEvaluateUnchecked(Expr, Context, Out, Offset) != ENodeLangEvalStatus::Ok || !Out.B) ++Failures;
		const uint64 Allocations = NodeLangTest::FNodeLangAllocWindow::End();
		ASSERT_THAT(IsTrue(bWindow, TEXT("the counting allocator was installed")));
		ASSERT_THAT(AreEqual(0, Failures));
		ASSERT_THAT(AreEqual(static_cast<uint64>(0), Allocations));
	}
};
#endif
