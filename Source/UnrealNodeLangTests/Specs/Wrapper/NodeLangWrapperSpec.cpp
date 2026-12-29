// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "Misc/AutomationTest.h"
#if WITH_AUTOMATION_TESTS
#include "CQTest.h"
#include "Support/NodeLangTestUtils.h"

#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"

#include <clocale>
#include <string>

namespace FNodeLangWrapperSpecPrivate
{
	using namespace NodeLangTest;

	const FString StrictBody = TEXT("x = node() \"\"\"\n    a\n      b\n    \"\"\"\n");
	const FString ShortBody = TEXT("x = node() \"\"\"\n    a\n  b\n    \"\"\"\n");
	const FString HeaderThenBody = TEXT("#! nodelang 0.4 d\nx = node() \"\"\"\n    a\n    b\n    \"\"\"\n");
	// Cyrillic (2 bytes each) and an emoji (4 bytes, a surrogate pair) on file line 2.
	const FString Unicode = TEXT("x = node() \"\"\"\n    Привет \U0001F600\n    \"\"\"\n");

	/** Switches LC_NUMERIC to a comma-decimal locale and the Unreal culture to Russian; restores both when it goes. */
	struct FScopedCommaLocale
	{
		std::string SavedLocale;
		FString SavedCulture;
		const char* Name = nullptr;

		FScopedCommaLocale()
		{
			const char* Current = std::setlocale(LC_NUMERIC, nullptr);
			SavedLocale = Current ? Current : "C";
			SavedCulture = FInternationalization::Get().GetCurrentCulture()->GetName();
			for (const char* Candidate : { "ru-RU", "de-DE", "ru_RU.UTF-8", "de_DE.UTF-8" })
			{
				if (std::setlocale(LC_NUMERIC, Candidate) && std::localeconv()->decimal_point[0] == ',') { Name = Candidate; break; }
			}
			if (!Name) std::setlocale(LC_NUMERIC, SavedLocale.c_str());
			FInternationalization::Get().SetCurrentCulture(TEXT("ru"));
		}
		~FScopedCommaLocale()
		{
			std::setlocale(LC_NUMERIC, SavedLocale.c_str());
			FInternationalization::Get().SetCurrentCulture(SavedCulture);
		}
	};

	/** Everything the wrapper reads or prints as a number. */
	struct FNumberSnapshot
	{
		bool bParsed = false;
		bool bCompiled = false;
		TArray<double> Values;     // the three args, then @pos x and y
		FString Formatted;
		TArray<double> Constants;  // of the compiled program
	};

	FNumberSnapshot TakeNumberSnapshot()
	{
		FNumberSnapshot S;
		const FParsed P = ParseText(TEXT("x = T(a: 0.5, b: 1e-3, c: -2.25) @pos(0.5, 2.75)\n"));
		if (P.bOk && P.Doc.Decls.Num() == 1 && P.Doc.Decls[0].Pos.IsSet())
		{
			S.bParsed = true;
			for (const FNodeLangArg& Arg : P.Doc.Decls[0].Args) S.Values.Add(Arg.Value.Number);
			S.Values.Add(P.Doc.Decls[0].Pos->X);
			S.Values.Add(P.Doc.Decls[0].Pos->Y);
		}
		FNodeLangEnvironment Env;
		Env.AddName(TEXT("Speed"), FNodeLangTypeDesc::Of(ENodeLangExprType::Number), false);
		const TCHAR* Source = TEXT("Speed > 0.5 and Speed < 1e-3 + 2.75 and Speed in 0.25..1.5e2");
		S.Formatted = NodeLangFormatExpr(Source, Env);
		FNodeLangExpr Expr;
		TArray<FNodeLangExprDiagnostic> Diags;
		S.bCompiled = NodeLangCompileExpr(Source, Env, Expr, Diags) && Expr.Constants.Num() > 0;
		for (const FNodeLangExprValue& C : Expr.Constants) S.Constants.Add(C.N);
		return S;
	}
}

TEST_CLASS_WITH_FLAGS(FNodeLangWrapperSpec, "NodeLang.Wrapper",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	TEST_METHOD(Dedent)
	{
		using namespace FNodeLangWrapperSpecPrivate;
		const FParsed Strict = ParseText(StrictBody);
		ASSERT_THAT(IsTrue(Strict.bOk && Strict.Doc.Decls.Num() == 1));
		ASSERT_THAT(AreEqual(FString(TEXT("a\n  b\n")), Strict.Doc.Decls[0].Body.Text));

		const FParsed Short = ParseText(ShortBody);
		ASSERT_THAT(IsFalse(Short.bOk));
		ASSERT_THAT(AreEqual(1, Short.Diags.Num()));
		ASSERT_THAT(AreEqual(3, Short.Diags[0].Line));
	}

	TEST_METHOD(BodyLine)
	{
		using namespace FNodeLangWrapperSpecPrivate;
		const FParsed P = ParseText(HeaderThenBody);
		ASSERT_THAT(IsTrue(P.bOk && P.Doc.Decls.Num() == 1));
		const FNodeLangBody& Body = P.Doc.Decls[0].Body;
		ASSERT_THAT(AreEqual(3, Body.BodyLine));
		ASSERT_THAT(AreEqual(Body.BodyLine, P.Doc.LineMap.FileLineForBodyLine(Body, 1)));
		ASSERT_THAT(AreEqual(4, P.Doc.LineMap.FileLineForBodyLine(Body, 2)));

		// A diagnostic raised inside a body (the under-indented second line) maps to its file line.
		const FParsed Short = ParseText(ShortBody);
		ASSERT_THAT(AreEqual(1, Short.Diags.Num()));
		ASSERT_THAT(AreEqual(Short.Diags[0].Line, Short.Doc.LineMap.FileLineForBodyLine(Short.Doc.Decls[0].Body, 2)));
	}

	TEST_METHOD(Utf8Tchar)
	{
		using namespace FNodeLangWrapperSpecPrivate;
		const TArray<uint8> Bytes = ToUtf8(Unicode, /*bBom*/ true);
		FNodeLangDocument Doc;
		TArray<FNodeLangDiagnostic> Diags;
		ASSERT_THAT(IsTrue(FNodeLang::Parse(Bytes, TEXT("u.ng"), Doc, Diags)));
		ASSERT_THAT(IsTrue(Doc.bHadUtf8Bom));
		ASSERT_THAT(AreEqual(3, Doc.LineMap.LineStartByte(1)));  // line 1 starts after the BOM in the original buffer
		ASSERT_THAT(AreEqual(0, Doc.LineMap.Utf8ToTchar(3)));
		ASSERT_THAT(IsTrue(Doc.Decls[0].Body.Text.Contains(TEXT("Привет \U0001F600"))));

		const int32 Start = Doc.LineMap.LineStartByte(2);  // the body line, indented by four spaces
		const int32 TcharStart = Unicode.Find(TEXT("П"));
		ASSERT_THAT(AreEqual(TcharStart - 4, Doc.LineMap.Utf8ToTchar(Start)));
		ASSERT_THAT(AreEqual(Start, Doc.LineMap.TcharToUtf8(TcharStart - 4)));
		const int32 Emoji = Start + 4 + 6 * 2 + 1;  // indent + six 2-byte letters + a space
		ASSERT_THAT(AreEqual(TcharStart + 7, Doc.LineMap.Utf8ToTchar(Emoji)));
		ASSERT_THAT(AreEqual(Emoji, Doc.LineMap.TcharToUtf8(TcharStart + 7)));
		ASSERT_THAT(AreEqual(Emoji + 4, Doc.LineMap.LineEndByte(2)));
		ASSERT_THAT(AreEqual(static_cast<uint8>('\n'), Bytes[Doc.LineMap.LineEndByte(2)]));
	}

	TEST_METHOD(DiagnosticPosition)
	{
		using namespace FNodeLangWrapperSpecPrivate;
		const FParsed Bad = ParseText(TEXT("x = node()\n   ?\n"));
		ASSERT_THAT(IsFalse(Bad.bOk));
		ASSERT_THAT(IsTrue(Bad.Diags.Num() >= 1));
		ASSERT_THAT(AreEqual(2, Bad.Diags[0].Line));
		ASSERT_THAT(AreEqual(4, Bad.Diags[0].ByteColumn));
		ASSERT_THAT(AreEqual(FString(TEXT("test.ng")), Bad.Diags[0].File));

		// The column counts bytes: the Cyrillic letter in the string takes two.
		const FParsed Bytes = ParseText(TEXT("k = node(a: \"д\") ?\n"));
		ASSERT_THAT(IsTrue(Bytes.Diags.Num() >= 1));
		ASSERT_THAT(AreEqual(1, Bytes.Diags[0].Line));
		ASSERT_THAT(AreEqual(19, Bytes.Diags[0].ByteColumn));
	}

	// API 1.1: what dialect plugins such as NodeLangPCG need beyond lines.
	TEST_METHOD(PosLocationsAndHelpers)
	{
		using namespace FNodeLangWrapperSpecPrivate;
		ASSERT_THAT(AreEqual(NODELANG_API_VERSION_MAJOR * 1000 + NODELANG_API_VERSION_MINOR, FNodeLang::GetApiVersion()));

		const FParsed P = ParseText(TEXT("pts = Sampler(_, Density: 0.5, On: true)  @pos(120, -40)\n  a -> b (when: x)\n"));
		ASSERT_THAT(IsTrue(P.bOk && P.Doc.Decls.Num() == 2));
		const FNodeLangDecl& Node = P.Doc.Decls[0];
		ASSERT_THAT(IsTrue(Node.Pos.IsSet()));
		ASSERT_THAT(IsTrue(Node.Pos->X == 120.0 && Node.Pos->Y == -40.0));
		ASSERT_THAT(AreEqual(1, Node.NameLocation.ByteColumn));
		ASSERT_THAT(AreEqual(7, Node.CalleeLocation.ByteColumn));
		ASSERT_THAT(IsTrue(Node.Args[0].Value.IsEmptySlot()));
		ASSERT_THAT(IsFalse(Node.Args[0].NameLocation.IsSet()));
		ASSERT_THAT(AreEqual(18, Node.Args[1].NameLocation.ByteColumn));
		ASSERT_THAT(AreEqual(FString(TEXT("True")), Node.Args[2].Value.ToImportText()));
		ASSERT_THAT(AreEqual(FString(TEXT("0.5")), Node.Args[1].Value.ToImportText()));

		const FNodeLangDecl& Edge = P.Doc.Decls[1];
		ASSERT_THAT(AreEqual(2, Edge.NameLocation.Line));
		ASSERT_THAT(AreEqual(3, Edge.NameLocation.ByteColumn));
		ASSERT_THAT(AreEqual(8, Edge.ToLocation.ByteColumn));
		ASSERT_THAT(IsFalse(Edge.Pos.IsSet()));

		ASSERT_THAT(IsTrue(P.Doc.Find(TEXT("pts")) == &Node));
		ASSERT_THAT(IsTrue(P.Doc.Find(TEXT("nope")) == nullptr));
		ASSERT_THAT(IsFalse(FNodeLang::HasErrors(P.Diags)));
		ASSERT_THAT(IsTrue(FNodeLang::HasErrors(ParseText(TEXT("x = (\n")).Diags)));

		ASSERT_THAT(AreEqual(FString(TEXT("BoundingShape")), FNodeLangWriter::SanitizeIdent(TEXT("Bounding Shape"))));
		ASSERT_THAT(AreEqual(FString(TEXT("_1st")), FNodeLangWriter::SanitizeIdent(TEXT("1st"))));
		ASSERT_THAT(IsTrue(FNodeLangWriter::IsIdent(TEXT("kebab-name"))));
		ASSERT_THAT(IsFalse(FNodeLangWriter::IsIdent(TEXT("param"))));
		ASSERT_THAT(AreEqual(FString(TEXT("\"a\\\"b\\n\"")), FNodeLangWriter::Quote(TEXT("a\"b\n"))));
		ASSERT_THAT(AreEqual(FString(TEXT("(X=2000,Y=0.5)")), FNodeLangWriter::TrimFloatZeros(TEXT("(X=2000.000000,Y=0.500000)"))));
		ASSERT_THAT(AreEqual(FString(TEXT("true")), FNodeLangWriter::LiteralFromExportText(TEXT("True"))));
		ASSERT_THAT(AreEqual(FString(TEXT("Random")), FNodeLangWriter::LiteralFromExportText(TEXT("Random"))));
		ASSERT_THAT(AreEqual(FString(TEXT("\"(X=1,Y=2)\"")), FNodeLangWriter::LiteralFromExportText(TEXT("(X=1,Y=2)"))));
	}

	/** Every literal the writer emits parses back to the same text and kind. */
	TEST_METHOD(WriterLiteralsReadBack)
	{
		using namespace NodeLangTest;
		// export text -> expected literal; bare numbers only when the lexer reads them, bools only in ExportText's case
		const TPair<const TCHAR*, const TCHAR*> Rows[] = {
			{ TEXT("+5"), TEXT("\"+5\"") }, { TEXT("-"), TEXT("\"-\"") }, { TEXT("."), TEXT("\".\"") }, { TEXT("+"), TEXT("\"+\"") },
			{ TEXT("true"), TEXT("\"true\"") }, { TEXT("TRUE"), TEXT("TRUE") /* a word, not the keyword: reads back as TRUE */ }, { TEXT("false"), TEXT("\"false\"") },
			{ TEXT("True"), TEXT("true") }, { TEXT("False"), TEXT("false") }, { TEXT("-1.5"), TEXT("-1.5") }, { TEXT("1.50"), TEXT("1.50") },
		};
		for (const TPair<const TCHAR*, const TCHAR*>& Row : Rows)
		{
			const FString Lit = FNodeLangWriter::LiteralFromExportText(Row.Key);
			ASSERT_THAT(AreEqual(FString(Row.Value), Lit, Row.Key));
			const FParsed P = ParseText(TEXT("x = T(k: ") + Lit + TEXT(")\n"));
			ASSERT_THAT(IsTrue(P.bOk, Row.Key));
			const FNodeLangValue& V = P.Doc.Decls[0].Args[0].Value;
			// the importer sees exactly the exported text again (bools as True/False)
			ASSERT_THAT(AreEqual(FString(Row.Key), V.ToImportText(), Row.Key));
		}
		ASSERT_THAT(IsTrue(FNodeLangWriter::IsNumber(TEXT(".5"))));
		ASSERT_THAT(IsFalse(FNodeLangWriter::IsNumber(TEXT("+5"))));
		// Escaped quotes keep protecting the rest of the string
		ASSERT_THAT(AreEqual(FString(TEXT("(A=\"x\\\" 1.50\",B=2.5)")), FNodeLangWriter::TrimFloatZeros(TEXT("(A=\"x\\\" 1.50\",B=2.50)"))));
	}

	// N6 (P1.1): numbers read and print the same under a comma-decimal C locale and a Russian Unreal culture.
	TEST_METHOD(NumbersIgnoreLocale)
	{
		using namespace FNodeLangWrapperSpecPrivate;
		const FNumberSnapshot InC = TakeNumberSnapshot();
		ASSERT_THAT(IsTrue(InC.bParsed && InC.bCompiled));
		ASSERT_THAT(IsTrue(InC.Values == TArray<double>({ 0.5, 0.001, -2.25, 0.5, 2.75 })));
		ASSERT_THAT(IsTrue(InC.Constants.Contains(0.5) && InC.Constants.Contains(0.25) && InC.Constants.Contains(150.0)));
		ASSERT_THAT(IsTrue(InC.Formatted.Contains(TEXT("0.5")) && InC.Formatted.Contains(TEXT("0.25..150")), *InC.Formatted));

		FScopedCommaLocale Comma;
		if (!Comma.Name)
		{
			TestRunner->AddWarning(TEXT("no comma-decimal C locale (de-DE, ru-RU) on this machine: the N6 check ran in \"C\" only"));
			return;
		}
		ASSERT_THAT(IsTrue(FCString::Atod(TEXT("0.5")) != 0.5, TEXT("the hazard is real: the C library reads 0.5 as 0 in this locale")));
		const FNumberSnapshot InComma = TakeNumberSnapshot();
		ASSERT_THAT(IsTrue(InComma.bParsed && InComma.bCompiled));
		ASSERT_THAT(IsTrue(InC.Values == InComma.Values));
		ASSERT_THAT(AreEqual(InC.Formatted, InComma.Formatted));
		ASSERT_THAT(IsTrue(InC.Constants == InComma.Constants));
	}

	// N18 (P1.3): the envelope code comes from where the error is raised.
	TEST_METHOD(DiagnosticCodes)
	{
		using namespace FNodeLangWrapperSpecPrivate;
		const TPair<const TCHAR*, int32> Rows[] = {
			{ TEXT("#! nodelang 9.9\nx = T()\n"), 1 },  // "unsupported NodeLang version" has no "header" in its text
			{ TEXT("#! nodelang\n"), 1 },
			{ TEXT("x = T(a: \"open\n"), 2 },
			{ TEXT("bad = Type(;)\n"), 3 },
			{ TEXT("}\n"), 4 },                          // grammar, not a lexical character
			{ TEXT("x = T()\nx = T()\n"), 4 },
		};
		for (const TPair<const TCHAR*, int32>& Row : Rows)
		{
			const FParsed P = ParseText(Row.Key);
			ASSERT_THAT(IsTrue(P.Diags.Num() >= 1, Row.Key));
			ASSERT_THAT(AreEqual(Row.Value, P.Diags[0].Code, Row.Key));
		}
		const FParsed Ok = ParseText(TEXT("x = T()\n"));
		TArray<FNodeLangDiagnostic> Diags;
		ASSERT_THAT(IsFalse(FNodeLang::CheckHeader(Ok.Doc, TEXT("d"), 0, 4, TEXT("test.ng"), Diags)));
		ASSERT_THAT(AreEqual(1, Diags.Num()));
		ASSERT_THAT(AreEqual(1, Diags[0].Code));
	}

	// Grammar 0.5 (API 2.4): the new value shapes, doc lines and helpers reach the Unreal types.
	TEST_METHOD(Grammar05Values)
	{
		const FString Source = TEXT("#! nodelang 0.5\n## Entry state.\n")
			TEXT("a = T(when: Falling and Speed > 100, at: (1, -2, 3.5), roles: [Speaker, Downed], vars: {Speed: 2, Mode: Run}, path: /Game/A/MM_Idle)\n")
			TEXT("b = section {\n  c = T(when: Grounded)\n}\n");
		FNodeLangDocument Doc;
		TArray<FNodeLangDiagnostic> Diags;
		ASSERT_THAT(IsTrue(FNodeLang::Parse(Source, TEXT("g05.ng"), Doc, Diags)));
		ASSERT_THAT(AreEqual(2, Doc.Decls.Num()));
		const FNodeLangDecl& A = Doc.Decls[0];
		ASSERT_THAT(AreEqual(FString(TEXT("Entry state.")), A.Doc));
		ASSERT_THAT(AreEqual(5, A.Args.Num()));

		const FNodeLangValue& When = A.Args[0].Value;
		ASSERT_THAT(IsTrue(When.Kind == ENodeLangValueKind::Expr));
		ASSERT_THAT(AreEqual(FString(TEXT("Falling and Speed > 100")), When.Text));
		const FNodeLangLocation Speed = When.LocationAt(12);  // "Speed" starts 12 bytes into the expression
		ASSERT_THAT(AreEqual(When.Line, Speed.Line));
		ASSERT_THAT(AreEqual(When.ByteColumn + 12, Speed.ByteColumn));

		const FNodeLangValue& At = A.Args[1].Value;
		ASSERT_THAT(IsTrue(At.Kind == ENodeLangValueKind::Tuple));
		ASSERT_THAT(AreEqual(3, At.Items.Num()));
		ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(At.Items[1].Number, -2.0)));

		const FNodeLangValue& Roles = A.Args[2].Value;
		ASSERT_THAT(IsTrue(Roles.Kind == ENodeLangValueKind::List));
		ASSERT_THAT(AreEqual(FString(TEXT("Downed")), Roles.Items[1].Text));

		const FNodeLangValue& Vars = A.Args[3].Value;
		ASSERT_THAT(IsTrue(Vars.Kind == ENodeLangValueKind::Map));
		ASSERT_THAT(AreEqual(2, Vars.Keys.Num()));
		ASSERT_THAT(AreEqual(FString(TEXT("Mode")), Vars.Keys[1]));
		ASSERT_THAT(AreEqual(FString(TEXT("Run")), Vars.Items[1].Text));

		const FNodeLangValue& Path = A.Args[4].Value;
		ASSERT_THAT(IsTrue(Path.Kind == ENodeLangValueKind::Path));
		ASSERT_THAT(AreEqual(FString(TEXT("/Game/A/MM_Idle.MM_Idle")), FNodeLang::ResolveObjectPath(Path.Text)));

		const FNodeLangDecl& B = Doc.Decls[1];
		ASSERT_THAT(IsTrue(B.Args.IsEmpty()));
		ASSERT_THAT(AreEqual(1, B.Children.Num()));
		ASSERT_THAT(IsTrue(B.Children[0].Args[0].Value.Kind == ENodeLangValueKind::Ident));  // one token keeps its 0.4 kind
	}

	TEST_METHOD(ResolveObjectPathLeavesFullPathsAlone)
	{
		ASSERT_THAT(AreEqual(FString(TEXT("/Game/A/B.C")), FNodeLang::ResolveObjectPath(TEXT("/Game/A/B.C"))));
		ASSERT_THAT(AreEqual(FString(TEXT("/Game/A/B.B")), FNodeLang::ResolveObjectPath(TEXT("/Game/A/B"))));
		ASSERT_THAT(AreEqual(FString(TEXT("Name")), FNodeLang::ResolveObjectPath(TEXT("Name"))));
		ASSERT_THAT(AreEqual(FString(), FNodeLang::ResolveObjectPath(FString())));
	}

	TEST_METHOD(LocationAtFollowsLineBreaks)
	{
		FNodeLangDocument Doc;
		TArray<FNodeLangDiagnostic> Diags;
		ASSERT_THAT(IsTrue(FNodeLang::Parse(FString(TEXT("a = T(when: (Falling\n    and Speed > 1))\n")), TEXT("ml.ng"), Doc, Diags)));
		const FNodeLangValue& When = Doc.Decls[0].Args[0].Value;
		ASSERT_THAT(IsTrue(When.Kind == ENodeLangValueKind::Expr));
		const FNodeLangLocation And = When.LocationAt(13);  // "(Falling\n" is 9 bytes, then 4 spaces
		ASSERT_THAT(AreEqual(2, And.Line));
		ASSERT_THAT(AreEqual(5, And.ByteColumn));
	}
};
#endif
