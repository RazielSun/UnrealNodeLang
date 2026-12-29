// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "Misc/AutomationTest.h"
#if WITH_AUTOMATION_TESTS
#include "CQTest.h"
#include "Support/NodeLangTestUtils.h"

namespace FNodeLangHeaderSpecPrivate
{
	using namespace NodeLangTest;

	/** Parses Source and checks it against the directorlab 0.4 dialect; returns the number of check errors. */
	int32 CheckErrors(const FString& Source, bool& bOutOk)
	{
		const FParsed P = ParseText(Source);
		TArray<FNodeLangDiagnostic> Diags;
		bOutOk = FNodeLang::CheckHeader(P.Doc, TEXTVIEW("directorlab"), 0, 4, TEXT("test.ng"), Diags);
		return Diags.Num();
	}
}

TEST_CLASS_WITH_FLAGS(FNodeLangHeaderSpec, "NodeLang.Header",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	TEST_METHOD(Optional)
	{
		const NodeLangTest::FParsed P = NodeLangTest::ParseText(TEXT("x = node()\n"));
		ASSERT_THAT(IsTrue(P.bOk));
		ASSERT_THAT(IsFalse(P.Doc.Header.bPresent));
		ASSERT_THAT(AreEqual(1, P.Doc.Decls.Num()));
	}

	TEST_METHOD(Required)
	{
		using namespace FNodeLangHeaderSpecPrivate;
		bool bOk = true;
		ASSERT_THAT(AreEqual(1, CheckErrors(TEXT("x = node()\n"), bOk)));
		ASSERT_THAT(IsFalse(bOk));
		ASSERT_THAT(AreEqual(1, CheckErrors(TEXT("#! nodelang 0.4 other\nx = node()\n"), bOk)));
		ASSERT_THAT(IsFalse(bOk));
		ASSERT_THAT(AreEqual(1, CheckErrors(TEXT("#! nodelang 0.3 directorlab\nx = node()\n"), bOk)));
		ASSERT_THAT(IsFalse(bOk));
		ASSERT_THAT(AreEqual(0, CheckErrors(TEXT("#! nodelang 0.4 directorlab\nx = node()\n"), bOk)));
		ASSERT_THAT(IsTrue(bOk));
	}

	/** API 2.3: dialect version in the fourth field, separate from the grammar version. */
	TEST_METHOD(DialectVersionParsed)
	{
		const NodeLangTest::FParsed P = NodeLangTest::ParseText(TEXT("#! nodelang 0.4 animantis 2\nx = node()\n"));
		ASSERT_THAT(IsTrue(P.bOk));
		ASSERT_THAT(AreEqual(0, P.Doc.Header.Major));
		ASSERT_THAT(AreEqual(4, P.Doc.Header.Minor));
		ASSERT_THAT(AreEqual(FString(TEXT("animantis")), P.Doc.Header.Dialect));
		ASSERT_THAT(AreEqual(2, P.Doc.Header.DialectVersion));
		const NodeLangTest::FParsed Old = NodeLangTest::ParseText(TEXT("#! nodelang 0.4 animantis\nx = node()\n"));
		ASSERT_THAT(IsTrue(Old.bOk));
		ASSERT_THAT(AreEqual(0, Old.Doc.Header.DialectVersion));
		for (const TCHAR* Bad : { TEXT("#! nodelang 0.4 animantis 0\n"), TEXT("#! nodelang 0.4 animantis 2x\n"), TEXT("#! nodelang 0.4 animantis 2 3\n"), TEXT("#! nodelang 0.4 animantis 2.1\n") })
		{
			const NodeLangTest::FParsed B = NodeLangTest::ParseText(Bad);
			ASSERT_THAT(IsFalse(B.bOk, Bad));
			ASSERT_THAT(AreEqual(1, B.Diags[0].Code, Bad));
		}
	}

	/** One rule, one set of messages: a missing header, another dialect, an old grammar, an unknown dialect version. */
	TEST_METHOD(Rule)
	{
		bool bShapeOk = true;  // at most one diagnostic, always NL0001 on line 1
		auto Check = [&bShapeOk](const TCHAR* Source, const FNodeLangHeaderRule& Rule, int32& OutVersion, FString& OutMessage)
		{
			const NodeLangTest::FParsed P = NodeLangTest::ParseText(Source);
			TArray<FNodeLangDiagnostic> Diags;
			const bool bOk = FNodeLang::CheckHeader(P.Doc, Rule, TEXT("t.ng"), Diags, &OutVersion);
			OutMessage = Diags.Num() ? Diags[0].Message : FString();
			if (Diags.Num() > 1 || (Diags.Num() == 1 && (Diags[0].Code != 1 || Diags[0].Line != 1))) bShapeOk = false;
			return bOk;
		};
		FNodeLangHeaderRule Anim(TEXT("animantis"), true, 1, 2);
		int32 V = 0; FString M;
		ASSERT_THAT(IsTrue(Check(TEXT("#! nodelang 0.4 animantis\n"), Anim, V, M)));
		ASSERT_THAT(AreEqual(1, V));  // pre-2.3 header = DefaultDialectVersion
		ASSERT_THAT(IsTrue(Check(TEXT("#! nodelang 0.4 AniMantis 2\n"), Anim, V, M)));  // dialect ignores case
		ASSERT_THAT(AreEqual(2, V));
		ASSERT_THAT(IsFalse(Check(TEXT("#! nodelang 0.4 animantis 3\n"), Anim, V, M)));
		ASSERT_THAT(AreEqual(FString(TEXT("unsupported version 3 of dialect 'animantis': expected 1 to 2")), M));
		ASSERT_THAT(IsFalse(Check(TEXT("#! nodelang 0.4 pcg\n"), Anim, V, M)));
		ASSERT_THAT(AreEqual(FString(TEXT("wrong dialect 'pcg': expected '#! nodelang 0.5 animantis 2'")), M));
		ASSERT_THAT(IsFalse(Check(TEXT("x = node()\n"), Anim, V, M)));
		ASSERT_THAT(AreEqual(FString(TEXT("missing header: expected '#! nodelang 0.5 animantis 2' on the first line")), M));
		ASSERT_THAT(IsFalse(Check(TEXT("#! nodelang 0.4\n"), Anim, V, M)));
		ASSERT_THAT(AreEqual(FString(TEXT("the header names no dialect: expected '#! nodelang 0.5 animantis 2'")), M));
		ASSERT_THAT(IsFalse(Check(TEXT("#! nodelang 0.3 animantis\n"), Anim, V, M)));
		ASSERT_THAT(AreEqual(FString(TEXT("unsupported NodeLang version 0.3 for dialect 'animantis': expected 0.4 or newer (this parser reads up to 0.5)")), M));
		// a grammar newer than the parser reads: Parse reported it, CheckHeader fails without a second diagnostic
		ASSERT_THAT(IsFalse(Check(TEXT("#! nodelang 0.9 animantis\n"), Anim, V, M)));
		ASSERT_THAT(IsTrue(M.IsEmpty()));

		FNodeLangHeaderRule Optional(TEXT("pcg"), false);
		ASSERT_THAT(IsTrue(Check(TEXT("x = node()\n"), Optional, V, M)));
		ASSERT_THAT(AreEqual(1, V));
		ASSERT_THAT(IsTrue(Check(TEXT("#! nodelang 0.4\nx = node()\n"), Optional, V, M)));
		ASSERT_THAT(IsFalse(Check(TEXT("#! nodelang 0.4 directorlab\n"), Optional, V, M)));
		ASSERT_THAT(AreEqual(FString(TEXT("wrong dialect 'directorlab': expected '#! nodelang 0.5 pcg'")), M));
		ASSERT_THAT(IsTrue(bShapeOk));

		// the pre-2.3 overload forwards: same messages, dialect ignoring case, minimum grammar instead of an exact one
		const NodeLangTest::FParsed P = NodeLangTest::ParseText(TEXT("#! nodelang 0.4 DirectorLab\n"));
		TArray<FNodeLangDiagnostic> Diags;
		ASSERT_THAT(IsTrue(FNodeLang::CheckHeader(P.Doc, TEXTVIEW("directorlab"), 0, 4, TEXT("t.ng"), Diags)));
		ASSERT_THAT(AreEqual(0, Diags.Num()));
	}

	TEST_METHOD(MakeHeaderRoundTrips)
	{
		ASSERT_THAT(AreEqual(FString(TEXT("#! nodelang 0.5 pcg")), FNodeLang::MakeHeader(TEXT("pcg"))));
		ASSERT_THAT(AreEqual(FString(TEXT("#! nodelang 0.5 animantis 2")), FNodeLang::MakeHeader(TEXT("animantis"), 2)));
		const NodeLangTest::FParsed P = NodeLangTest::ParseText(FNodeLang::MakeHeader(TEXT("a.b"), 7) + TEXT("\nx = node()\n"));
		ASSERT_THAT(IsTrue(P.bOk));
		ASSERT_THAT(AreEqual(7, P.Doc.Header.DialectVersion));
		int32 Major = 0, Minor = 0;
		FNodeLang::GetGrammarVersion(Major, Minor);
		ASSERT_THAT(AreEqual(NODELANG_GRAMMAR_VERSION_MAJOR, Major));
		ASSERT_THAT(AreEqual(NODELANG_GRAMMAR_VERSION_MINOR, Minor));
		ASSERT_THAT(AreEqual(NODELANG_API_VERSION, FNodeLang::GetApiVersion()));
		NODELANG_REQUIRE_API(2, 3);
		static_assert(NODELANG_API_AT_LEAST(2, 0) && !NODELANG_API_AT_LEAST(1, 0) && !NODELANG_API_AT_LEAST(2, 99), "NODELANG_API_AT_LEAST");
	}

	TEST_METHOD(FutureVersion)
	{
		const NodeLangTest::FParsed P = NodeLangTest::ParseText(TEXT("#! nodelang 0.9 directorlab\nx = node()\ny = node()\n"));
		ASSERT_THAT(IsFalse(P.bOk));
		ASSERT_THAT(AreEqual(1, P.Diags.Num()));
		ASSERT_THAT(AreEqual(0, P.Doc.Decls.Num()));
		ASSERT_THAT(AreEqual(1, P.Diags[0].Line));
	}
};
#endif
