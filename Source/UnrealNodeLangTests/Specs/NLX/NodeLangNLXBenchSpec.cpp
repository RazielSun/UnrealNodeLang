// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "Misc/AutomationTest.h"
#if WITH_AUTOMATION_TESTS
#include "CQTest.h"

#include "HAL/PlatformTime.h"
#include "NodeLangExprCompiler.h"

// Informational: ns per evaluation for the 13 unique AniMantis-style conditions of the platform plan census. Never fails on timing.
TEST_CLASS_WITH_FLAGS(FNodeLangNLXBenchSpec, "NodeLang.NLX",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	TEST_METHOD(Bench)
	{
		FNodeLangEnvironment Env;
		Env.SetWordCompareAliases(true);
		const FNodeLangTypeDesc Bool = FNodeLangTypeDesc::Of(ENodeLangExprType::Bool);
		const FNodeLangTypeDesc Num = FNodeLangTypeDesc::Of(ENodeLangExprType::Number);
		Env.AddName(FName(TEXT("Falling")), Bool, false);
		Env.AddName(FName(TEXT("ShouldMove")), Bool, false);
		Env.AddName(FName(TEXT("VerticalSpeed")), Num, false);
		Env.AddName(FName(TEXT("time_remaining")), Num, false);

		const TCHAR* const Conditions[] = {
			TEXT("not Falling"), TEXT("Falling"), TEXT("time_remaining lt 0.1"), TEXT("ShouldMove or time_remaining lt 0.15"),
			TEXT("Falling and VerticalSpeed gt 100"), TEXT("not Falling and not ShouldMove"), TEXT("ShouldMove and time_remaining ge 0.1"),
			TEXT("VerticalSpeed gt 100"), TEXT("VerticalSpeed lt -100"), TEXT("Falling and VerticalSpeed lt 0"),
			TEXT("not ShouldMove or Falling"), TEXT("time_remaining lt 0.3 and not Falling"), TEXT("ShouldMove and not Falling and time_remaining gt 0.05") };

		TArray<FNodeLangExprValue> Slots;
		for (int32 I = 0; I < 4; ++I) Slots.AddDefaulted();
		Slots[0].Type = ENodeLangExprType::Bool; Slots[0].B = false;
		Slots[1].Type = ENodeLangExprType::Bool; Slots[1].B = true;
		Slots[2].Type = ENodeLangExprType::Number; Slots[2].N = 150;
		Slots[3].Type = ENodeLangExprType::Number; Slots[3].N = 0.12;

		constexpr int32 Iterations = 200000;
		double TotalNs = 0;
		int32 Count = 0;
		for (const TCHAR* Condition : Conditions)
		{
			FNodeLangExpr Expr; TArray<FNodeLangExprDiagnostic> Diags;
			ASSERT_THAT(IsTrue(NodeLangCompileExpr(Condition, Env, Expr, Diags)));
			TArray<FNodeLangExprValue> Stack; Stack.SetNum(Expr.MaxStack);
			FNodeLangEvalContext Context; Context.Slots = Slots; Context.Stack = Stack; Context.EnvironmentHash = Env.GetHash();
			FNodeLangExprValue Out; int32 Offset = 0; int32 Sink = 0;
			const double Start = FPlatformTime::Seconds();
			for (int32 I = 0; I < Iterations; ++I) { NodeLangEvaluateUnchecked(Expr, Context, Out, Offset); Sink += Out.B ? 1 : 0; }
			const double Ns = (FPlatformTime::Seconds() - Start) * 1e9 / Iterations;
			TotalNs += Ns; ++Count;
			AddInfo(FString::Printf(TEXT("%s: %.1f ns/eval (sink %d)"), Condition, Ns, Sink));
		}
		AddInfo(FString::Printf(TEXT("mean over %d conditions: %.1f ns/eval"), Count, TotalNs / FMath::Max(1, Count)));
		ASSERT_THAT(AreEqual(13, Count));
	}
};
#endif
