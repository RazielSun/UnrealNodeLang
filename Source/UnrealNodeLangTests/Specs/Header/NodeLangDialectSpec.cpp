// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "Misc/AutomationTest.h"
#if WITH_AUTOMATION_TESTS
#include "CQTest.h"
#include "NodeLangDialect.h"
#include "NodeLangExpr.h"
#include "Support/NodeLangTestUtils.h"

NODELANG_REQUIRE_API(2, 3);

// Wave 5: FNodeLangDialect, the shared dialect helpers (header, forbidden constructs, diagnostics, property literals).
TEST_CLASS_WITH_FLAGS(FNodeLangDialectSpec, "NodeLang.Header.Dialect",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	TEST_METHOD(ForbidAndDiagnostics)
	{
		NodeLangTest::FParsed P = NodeLangTest::ParseText(TEXT(
			"#! nodelang 0.4 flat\n"
			"param Speed: \"Double\" = 2\n"
			"a = T() @pos(1, 2)\n"
			"b = T() {\n  c = T()\n}\n"
			"a -> b\n"
			"d = T() \"\"\"\n  text\n  \"\"\"\n"
			"e = T()\n"));
		ASSERT_THAT(IsTrue(P.bOk));
		FNodeLangDialect Dialect(FNodeLangHeaderRule(TEXT("flat")), TEXT("f.ng"), P.Diags);
		ASSERT_THAT(AreEqual(1, Dialect.CheckHeader(P.Doc)));
		const int32 Added = Dialect.Forbid(P.Doc, ENodeLangConstruct::Blocks | ENodeLangConstruct::Bodies | ENodeLangConstruct::Edges | ENodeLangConstruct::Params);
		ASSERT_THAT(AreEqual(4, Added));
		ASSERT_THAT(AreEqual(4, P.Diags.Num()));
		ASSERT_THAT(AreEqual(FString(TEXT("param declarations are not flat syntax")), P.Diags[3].Message));
		ASSERT_THAT(AreEqual(FString(TEXT("f.ng")), P.Diags[0].File));
		ASSERT_THAT(AreEqual(2, P.Doc.Decls.Num()));   // a (with @pos: allowed here) and e
		ASSERT_THAT(AreEqual(0, P.Doc.Params.Num()));
		ASSERT_THAT(IsTrue(Dialect.HasErrors()));
		FNodeLangDiagnostic& W = Dialect.Warning({ 7, 3 }, TEXT("w"));
		ASSERT_THAT(IsTrue(W.Severity == ENodeLangSeverity::Warning && W.Line == 7 && W.ByteColumn == 3 && W.Code == 0));
	}

	/** For every exporter: strings and names quoted, zeros trimmed only from numeric text. */
	TEST_METHOD(LiteralForProperty)
	{
		const UScriptStruct* S = FNodeLangExpr::StaticStruct();
		const FProperty* Source = S->FindPropertyByName(TEXT("Source"));      // FString
		const FProperty* MaxStack = S->FindPropertyByName(TEXT("MaxStack"));  // int32
		const FProperty* Ops = S->FindPropertyByName(TEXT("Ops"));            // TArray of a struct of integers
		const FProperty* Strings = S->FindPropertyByName(TEXT("Strings"));    // TArray<FString>
		ASSERT_THAT(IsTrue(Source && MaxStack && Ops && Strings));
		ASSERT_THAT(AreEqual(FString(TEXT("\"1.50\"")), FNodeLangDialect::LiteralForProperty(Source, TEXT("1.50"))));
		ASSERT_THAT(AreEqual(FString(TEXT("\"true\"")), FNodeLangDialect::LiteralForProperty(Source, TEXT("true"))));
		ASSERT_THAT(AreEqual(FString(TEXT("\"-\"")), FNodeLangDialect::LiteralForProperty(Source, TEXT("-"))));
		ASSERT_THAT(AreEqual(FString(TEXT("3")), FNodeLangDialect::LiteralForProperty(MaxStack, TEXT("3"))));
		ASSERT_THAT(IsTrue(FNodeLangDialect::IsNumericOnly(Ops)));
		ASSERT_THAT(IsFalse(FNodeLangDialect::IsNumericOnly(Strings)));
		ASSERT_THAT(AreEqual(FString(TEXT("\"(\\\"1.50\\\")\"")), FNodeLangDialect::LiteralForProperty(Strings, TEXT("(\"1.50\")"))));
		ASSERT_THAT(AreEqual(FString(TEXT("true")), FNodeLangDialect::LiteralForProperty(nullptr, TEXT("True"))));
	}
};
#endif
