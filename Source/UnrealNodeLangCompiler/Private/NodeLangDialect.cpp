// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "NodeLangDialect.h"

#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

FNodeLangDialect::FNodeLangDialect(FNodeLangHeaderRule InRule, FString InFile, TArray<FNodeLangDiagnostic>& OutDiags)
	: Rule(MoveTemp(InRule)), File(MoveTemp(InFile)), Diags(OutDiags)
{
}

int32 FNodeLangDialect::CheckHeader(const FNodeLangDocument& Doc)
{
	int32 Version = 0;
	return FNodeLang::CheckHeader(Doc, Rule, File, Diags, &Version) ? Version : 0;
}

FNodeLangDiagnostic& FNodeLangDialect::Error(const FNodeLangLocation& Where, FString Message, const int32 Code)
{
	FNodeLangDiagnostic& D = Diags.AddDefaulted_GetRef();
	D.Severity = ENodeLangSeverity::Error;
	D.Message = MoveTemp(Message);
	D.File = File;
	D.Line = Where.Line;
	D.ByteColumn = Where.ByteColumn;
	D.Code = Code;
	return D;
}

FNodeLangDiagnostic& FNodeLangDialect::Warning(const FNodeLangLocation& Where, FString Message, const int32 Code)
{
	FNodeLangDiagnostic& D = Error(Where, MoveTemp(Message), Code);
	D.Severity = ENodeLangSeverity::Warning;
	return D;
}

int32 FNodeLangDialect::Forbid(FNodeLangDocument& Doc, const ENodeLangConstruct Forbidden, const bool bRemove)
{
	const int32 Before = Diags.Num();
	auto Not = [this](const FNodeLangLocation& Where, const TCHAR* What) { Error(Where, FString::Printf(TEXT("%s %s not %s syntax"), What, FCString::Strchr(What, ' ') ? TEXT("are") : TEXT("is"), *Rule.Dialect)); };
	auto Has = [Forbidden](const ENodeLangConstruct C) { return EnumHasAnyFlags(Forbidden, C); };
	Doc.Decls.RemoveAll([&](const FNodeLangDecl& D)
	{
		bool bBad = false;
		if (D.Kind == ENodeLangDeclKind::Edge && Has(ENodeLangConstruct::Edges)) { Not(D.Location, TEXT("edges (a -> b)")); return bRemove; }
		if (D.Kind == ENodeLangDeclKind::Anonymous && Has(ENodeLangConstruct::Anonymous)) { Not(D.Location, TEXT("anonymous statements and sections")); return bRemove; }
		if (D.Children.Num() && Has(ENodeLangConstruct::Blocks)) { Not(D.Location, TEXT("blocks { }")); bBad = true; }
		if (D.Body.bPresent && Has(ENodeLangConstruct::Bodies)) { Not(D.Location, TEXT("\"\"\" bodies")); bBad = true; }
		if (D.Pos.IsSet() && Has(ENodeLangConstruct::Pos)) { Not(D.Location, TEXT("@pos")); bBad = true; }
		return bBad && bRemove;
	});
	auto Section = [&](auto& Items, const ENodeLangConstruct C, const TCHAR* What)
	{
		if (!Has(C)) return;
		for (const auto& Item : Items) Not(Item.Location, What);
		if (bRemove) Items.Reset();
	};
	Section(Doc.Params, ENodeLangConstruct::Params, TEXT("param declarations"));
	Section(Doc.InputPins, ENodeLangConstruct::Pins, TEXT("input declarations"));
	Section(Doc.OutputPins, ENodeLangConstruct::Pins, TEXT("output pin declarations"));
	Section(Doc.Outputs, ENodeLangConstruct::Outputs, TEXT("output statements"));
	return Diags.Num() - Before;
}

static bool IsNumericOnlyImpl(const FProperty* P, const int32 Depth)
{
	if (!P || Depth > 8) return false;
	if (P->IsA<FNumericProperty>() || P->IsA<FBoolProperty>() || P->IsA<FEnumProperty>()) return true;
	if (const FArrayProperty* AP = CastField<FArrayProperty>(P)) return IsNumericOnlyImpl(AP->Inner, Depth + 1);
	if (const FSetProperty* SP = CastField<FSetProperty>(P)) return IsNumericOnlyImpl(SP->ElementProp, Depth + 1);
	if (const FMapProperty* MP = CastField<FMapProperty>(P)) return IsNumericOnlyImpl(MP->KeyProp, Depth + 1) && IsNumericOnlyImpl(MP->ValueProp, Depth + 1);
	if (const FStructProperty* StP = CastField<FStructProperty>(P))
	{
		bool bAny = false;
		for (TFieldIterator<FProperty> It(StP->Struct); It; ++It) { if (!IsNumericOnlyImpl(*It, Depth + 1)) return false; bAny = true; }
		return bAny;
	}
	return false;
}

bool FNodeLangDialect::IsNumericOnly(const FProperty* P) { return IsNumericOnlyImpl(P, 0); }

FString FNodeLangDialect::LiteralForProperty(const FProperty* P, const FString& ExportText)
{
	if (P && (P->IsA<FStrProperty>() || P->IsA<FNameProperty>() || P->IsA<FTextProperty>())) return FNodeLangWriter::Quote(ExportText);
	return FNodeLangWriter::LiteralFromExportText(IsNumericOnly(P) ? FNodeLangWriter::TrimFloatZeros(ExportText) : ExportText);
}
