// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "Misc/AutomationTest.h"
#if WITH_AUTOMATION_TESTS
#include "CQTest.h"
#include "Support/NodeLangTestUtils.h"
#include "Support/NodeLangCountingMalloc.h"

#include "NodeLangExprCompiler.h"

// Holes in the FNodeLangEnvironment API. Enum ids are checked, 16-bit slots and ids cannot
// overflow, duplicates are reported, an environment moves, and GetHash is cached.
namespace FNodeLangEnvironmentSpecPrivate
{
	const FNodeLangTypeDesc Num = FNodeLangTypeDesc::Of(ENodeLangExprType::Number);
	const FNodeLangTypeDesc Bool = FNodeLangTypeDesc::Of(ENodeLangExprType::Bool);

	/** Compiles against Env and returns the first diagnostic code (0 when it compiled). */
	int32 FirstCode(const TCHAR* Source, const FNodeLangEnvironment& Env)
	{
		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		if (NodeLangCompileExpr(Source, Env, Expr, Diags)) return 0;
		return Diags.Num() > 0 ? Diags[0].Code : -1;
	}

	bool ErrorsContain(const FNodeLangEnvironment& Env, const TCHAR* Text)
	{
		for (const FString& E : Env.GetErrors()) if (E.Contains(Text)) return true;
		return false;
	}

	FNodeLangEnvironment MakeSpeedEnvironment()
	{
		FNodeLangEnvironment Env;
		Env.AddName(TEXT("Speed"), Num, false);
		Env.SetWordCompareAliases(true);
		Env.AddName(TEXT("Speed"), Bool, false);  // a duplicate: its error moves along with the declarations
		return Env;                                // needs the move constructor
	}
}

TEST_CLASS_WITH_FLAGS(FNodeLangEnvironmentSpec, "NodeLang.Environment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	/** An ensure logs a "Handled ensure" banner, its condition, the message and a stack as separate messages. */
	void ExpectEnsures()
	{
		for (const TCHAR* Line : { TEXT("Handled ensure"), TEXT("Ensure condition failed"), TEXT("NodeLang environment:"), TEXT("Stack:"), TEXT("[Callstack]") })
		{
			TestRunner->AddExpectedMessagePlain(Line, ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, /*Occurrences=*/0);
		}
		TestRunner->AddExpectedMessagePlain(TEXT(""), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Exact, /*Occurrences=*/0);
		TestRunner->AddExpectedMessagePlain(TEXT("Script Stack"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, /*Occurrences=*/0);
	}

	TEST_METHOD(EnumIdIsChecked)
	{
		using namespace FNodeLangEnvironmentSpecPrivate;
		ExpectEnsures();
		FNodeLangEnvironment Env;
		const FName Mood[] = { TEXT("Calm"), TEXT("Angry") };
		ASSERT_THAT(AreEqual(0, Env.AddEnum(TEXT("Mood"), Mood)));
		const FString Before = Env.GetCanonical();

		// INDEX_NONE (the default EnumId) must not silently become enum 0, and an id past the last enum is no enum either.
		ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddName(TEXT("Unset"), FNodeLangTypeDesc::Of(ENodeLangExprType::Enum), false)));
		ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddName(TEXT("Stale"), FNodeLangTypeDesc::OfEnum(1), false)));
		FNodeLangTypeDesc List = FNodeLangTypeDesc::Of(ENodeLangExprType::List);
		List.Element = ENodeLangExprType::Enum;
		ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddName(TEXT("Moods"), List, false)));
		const FNodeLangTypeDesc BadParam[] = { FNodeLangTypeDesc::OfEnum(7) };
		ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddFunction(TEXT("f"), BadParam, Num)));
		ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddFunction(TEXT("g"), {}, FNodeLangTypeDesc::Of(ENodeLangExprType::Enum))));
		ASSERT_THAT(AreEqual(5, Env.GetErrors().Num()));
		ASSERT_THAT(IsTrue(ErrorsContain(Env, TEXT("name 'Unset': enum id -1 is not an AddEnum result"))));
		ASSERT_THAT(AreEqual(Before, Env.GetCanonical(), TEXT("a rejected declaration adds nothing")));

		// A rejected name is unknown to the compiler (NLX0008), not an alias of enum 0.
		ASSERT_THAT(AreEqual(8, FirstCode(TEXT("Unset == Calm"), Env)));
		ASSERT_THAT(AreEqual(0, Env.AddName(TEXT("Current"), FNodeLangTypeDesc::OfEnum(0), false)));
		ASSERT_THAT(AreEqual(0, FirstCode(TEXT("Current == Angry"), Env)));
	}

	TEST_METHOD(SixteenBitLimits)
	{
		using namespace FNodeLangEnvironmentSpecPrivate;
		ExpectEnsures();
		{
			FNodeLangEnvironment Env;
			int32 Last = INDEX_NONE;
			for (int32 I = 0; I < 65536; ++I) Last = Env.AddName(FName(TEXT("n"), I + 1), Num, false);
			ASSERT_THAT(AreEqual(65535, Last));
			ASSERT_THAT(IsFalse(Env.HasErrors()));
			ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddName(TEXT("one_too_many"), Num, false)));
			ASSERT_THAT(AreEqual(1, Env.GetErrors().Num()));
			ASSERT_THAT(IsTrue(ErrorsContain(Env, TEXT("more than 65536 names"))));
		}
		{
			FNodeLangEnvironment Env;
			int32 Last = INDEX_NONE;
			for (int32 I = 0; I < 65536; ++I) Last = Env.AddFunction(FName(TEXT("f"), I + 1), {}, Num);
			ASSERT_THAT(AreEqual(65535, Last));
			ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddFunction(TEXT("one_too_many"), {}, Num)));
			ASSERT_THAT(IsTrue(ErrorsContain(Env, TEXT("more than 65536 functions"))));
		}
		{
			FNodeLangEnvironment Env;
			const FName Value[] = { TEXT("V") };
			int32 Last = INDEX_NONE;
			for (int32 I = 0; I < 65536; ++I) Last = Env.AddEnum(FName(TEXT("e"), I + 1), Value);
			ASSERT_THAT(AreEqual(65535, Last));
			ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddEnum(TEXT("one_too_many"), Value)));
			ASSERT_THAT(IsTrue(ErrorsContain(Env, TEXT("more than 65536 enums"))));
		}
		{
			// A call's argument count is 8-bit.
			FNodeLangEnvironment Env;
			TArray<FNodeLangTypeDesc> Params;
			Params.Init(Num, 256);
			ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddFunction(TEXT("wide"), Params, Num)));
			Params.SetNum(255);
			ASSERT_THAT(AreEqual(0, Env.AddFunction(TEXT("wide"), Params, Num)));
			ASSERT_THAT(AreEqual(1, Env.GetErrors().Num()));
		}
	}

	TEST_METHOD(DuplicatesAreReported)
	{
		using namespace FNodeLangEnvironmentSpecPrivate;
		FNodeLangEnvironment Env;
		ASSERT_THAT(AreEqual(0, Env.AddName(TEXT("Speed"), Num, false)));
		ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddName(TEXT("Speed"), Bool, false)));
		// FName identity is case-insensitive, like the environment hash: "speed" would collide in a cooked game.
		ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddName(TEXT("speed"), Num, false)));
		ASSERT_THAT(AreEqual(1, Env.AddName(TEXT("$gold"), Num, false)));

		const FName Mood[] = { TEXT("Calm"), TEXT("Angry") };
		const FName Other[] = { TEXT("X") };
		const FName Twice[] = { TEXT("Idle"), TEXT("Flee"), TEXT("Idle") };
		const FName Intent[] = { TEXT("Idle"), TEXT("Flee") };
		ASSERT_THAT(AreEqual(0, Env.AddEnum(TEXT("Mood"), Mood)));
		ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddEnum(TEXT("Mood"), Other)));
		ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddEnum(TEXT("Intent"), Twice)));
		ASSERT_THAT(AreEqual(1, Env.AddEnum(TEXT("Intent"), Intent)));
		// A name may share an enum's spelling (NLX resolves enum-typed comparisons first): not a duplicate.
		ASSERT_THAT(AreEqual(2, Env.AddName(TEXT("Intent"), FNodeLangTypeDesc::OfEnum(1), false)));

		// Overloads differ by parameters; an identical one is kept (ids stay stable) but reported, and its calls are ambiguous.
		const FNodeLangTypeDesc OneNum[] = { Num };
		const FNodeLangTypeDesc OneBool[] = { Bool };
		ASSERT_THAT(AreEqual(0, Env.AddFunction(TEXT("dup"), OneNum, Num)));
		ASSERT_THAT(AreEqual(1, Env.AddFunction(TEXT("dup"), OneBool, Num)));
		ASSERT_THAT(AreEqual(4, Env.GetErrors().Num()));  // Speed, speed, Mood, Idle
		ASSERT_THAT(AreEqual(2, Env.AddFunction(TEXT("dup"), OneNum, Bool)));
		ASSERT_THAT(AreEqual(5, Env.GetErrors().Num()));
		FNodeLangFunctionParam KeyA; KeyA.Type = FNodeLangTypeDesc::Of(ENodeLangExprType::String); KeyA.bLiteralString = true; KeyA.RequiredString = TEXT("A");
		FNodeLangFunctionParam KeyB = KeyA; KeyB.RequiredString = TEXT("B");
		ASSERT_THAT(AreEqual(3, Env.AddFunctionOverload(TEXT("pick"), MakeArrayView(&KeyA, 1), Num)));
		ASSERT_THAT(AreEqual(4, Env.AddFunctionOverload(TEXT("pick"), MakeArrayView(&KeyB, 1), Bool)));
		ASSERT_THAT(AreEqual(5, Env.GetErrors().Num(), TEXT("different literal constraints are different overloads")));

		ASSERT_THAT(IsTrue(ErrorsContain(Env, TEXT("duplicate name 'Speed'"))));
		ASSERT_THAT(IsTrue(ErrorsContain(Env, TEXT("duplicate enum 'Mood'"))));
		ASSERT_THAT(IsTrue(ErrorsContain(Env, TEXT("enum 'Intent': duplicate value 'Idle'"))));
		ASSERT_THAT(IsTrue(ErrorsContain(Env, TEXT("function 'dup': overload 2 has the same parameters as overload 0"))));
		ASSERT_THAT(AreEqual(13, FirstCode(TEXT("dup(1) > 0"), Env)));  // NLX0013 ambiguous
		ASSERT_THAT(AreEqual(0, FirstCode(TEXT("dup(true) > 0 and Speed > 1"), Env)));
	}

	TEST_METHOD(MovesWithItsDeclarations)
	{
		using namespace FNodeLangEnvironmentSpecPrivate;
		FNodeLangEnvironment Built = MakeSpeedEnvironment();
		ASSERT_THAT(AreEqual(1, Built.GetErrors().Num()));
		ASSERT_THAT(AreEqual(0, FirstCode(TEXT("Speed gt 1"), Built)));
		const uint64 Hash = Built.GetHash();
		const FString Canonical = Built.GetCanonical();

		FNodeLangEnvironment Moved(MoveTemp(Built));
		ASSERT_THAT(IsTrue(Moved.GetHash() == Hash));
		ASSERT_THAT(AreEqual(Canonical, Moved.GetCanonical()));
		ASSERT_THAT(AreEqual(1, Moved.GetErrors().Num()));

		// The moved-from environment is empty and still usable.
		const FNodeLangEnvironment Empty;
		ASSERT_THAT(AreEqual(Empty.GetCanonical(), Built.GetCanonical()));
		ASSERT_THAT(IsTrue(Built.GetHash() == Empty.GetHash()));
		ASSERT_THAT(IsFalse(Built.HasErrors()));
		ASSERT_THAT(AreEqual(0, Built.AddName(TEXT("Speed"), Num, false)));

		FNodeLangEnvironment Assigned;
		Assigned.AddName(TEXT("Other"), Bool, false);
		Assigned = MoveTemp(Moved);
		ASSERT_THAT(IsTrue(Assigned.GetHash() == Hash));
		ASSERT_THAT(AreEqual(0, FirstCode(TEXT("Speed gt 1"), Assigned)));

		// Programs compiled against the original stay compatible with the moved environment.
		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		ASSERT_THAT(IsTrue(NodeLangCompileExpr(TEXT("Speed > 2"), Assigned, Expr, Diags)));
		ASSERT_THAT(IsTrue(Expr.IsCompatible(Hash)));
	}

	TEST_METHOD(HashIsCached)
	{
		using namespace FNodeLangEnvironmentSpecPrivate;
		FNodeLangEnvironment Env;
		Env.AddName(TEXT("a"), Num, false);
		const uint64 First = Env.GetHash();

		// Repeated calls reuse the cached value: no canonical text, no allocation.
		uint64 Same = 0;
		const bool bWindow = NodeLangTest::FNodeLangAllocWindow::Begin();
		for (int32 I = 0; I < 1000; ++I) Same |= Env.GetHash() ^ First;
		const uint64 Allocations = NodeLangTest::FNodeLangAllocWindow::End();
		ASSERT_THAT(IsTrue(bWindow, TEXT("the counting allocator was installed")));
		ASSERT_THAT(AreEqual(static_cast<uint64>(0), Allocations));
		ASSERT_THAT(IsTrue(Same == 0));

		// Every change invalidates the cache: the hash equals that of an environment built fresh with the same declarations.
		auto Fresh = [](bool bB, bool bAliases, bool bDollar)
		{
			FNodeLangEnvironment E;
			E.AddName(TEXT("a"), FNodeLangTypeDesc::Of(ENodeLangExprType::Number), false);
			if (bB) E.AddName(TEXT("b"), FNodeLangTypeDesc::Of(ENodeLangExprType::Bool), false);
			E.SetWordCompareAliases(bAliases);
			E.SetDollarNames(bDollar);
			return E.GetHash();
		};
		ASSERT_THAT(IsTrue(First == Fresh(false, false, false)));
		Env.AddName(TEXT("b"), Bool, false);
		ASSERT_THAT(IsTrue(Env.GetHash() != First));
		ASSERT_THAT(IsTrue(Env.GetHash() == Fresh(true, false, false)));
		Env.SetWordCompareAliases(true);
		ASSERT_THAT(IsTrue(Env.GetHash() == Fresh(true, true, false)));
		Env.SetDollarNames(true);
		ASSERT_THAT(IsTrue(Env.GetHash() == Fresh(true, true, true)));
		const uint64 BeforeReject = Env.GetHash();
		ASSERT_THAT(AreEqual(INDEX_NONE, Env.AddName(TEXT("b"), Num, false)));
		ASSERT_THAT(IsTrue(Env.GetHash() == BeforeReject, TEXT("a rejected declaration leaves the hash alone")));
	}
};
#endif
