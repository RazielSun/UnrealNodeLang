// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "NodeLang.h"

#include "NodeLangInternal.h"

#include "Algo/AnyOf.h"

namespace NodeLangPrivate
{
	namespace FNodeLangPrivate
	{
		bool IsContinuation(const uint8 B) { return (B & 0xC0) == 0x80; }

		/** Length of the well-formed UTF-8 sequence at Index, or 0 when malformed. */
		int32 SequenceLength(TConstArrayView<uint8> Bytes, const int32 Index)
		{
			const uint8 B = Bytes[Index];
			if (B < 0x80) return 1;
			const int32 Len = B >= 0xF0 ? 4 : B >= 0xE0 ? 3 : B >= 0xC2 ? 2 : 0;
			if (Len == 0 || B > 0xF4 || Index + Len > Bytes.Num()) return 0;
			for (int32 i = 1; i < Len; ++i) if (!IsContinuation(Bytes[Index + i])) return 0;
			if (B == 0xE0 && Bytes[Index + 1] < 0xA0) return 0;   // overlong
			if (B == 0xED && Bytes[Index + 1] >= 0xA0) return 0;  // surrogate
			if (B == 0xF0 && Bytes[Index + 1] < 0x90) return 0;   // overlong
			if (B == 0xF4 && Bytes[Index + 1] >= 0x90) return 0;  // > U+10FFFF
			return Len;
		}
	}
	using namespace FNodeLangPrivate;

	int32 FindInvalidUtf8(TConstArrayView<uint8> Bytes)
	{
		for (int32 i = 0; i < Bytes.Num();)
		{
			const int32 Len = SequenceLength(Bytes, i);
			if (Len == 0) return i;
			i += Len;
		}
		return INDEX_NONE;
	}

	void BuildLineMap(TConstArrayView<uint8> Original, const int32 BomBytes, FNodeLangLineMap& Out)
	{
		Out.NumBytes = Original.Num();
		Out.LineStarts.Reset();
		Out.LineStarts.Add(BomBytes);  // line 1 starts after the BOM: write-back must never insert before it
		Out.ByteToTchar.Reset();
		Out.ByteToTchar.Reserve(Original.Num() + 1);
		Out.TcharToByte.Reset();
		int32 Tchar = 0;
		for (int32 i = 0; i < Original.Num();)
		{
			if (i < BomBytes)
			{
				Out.ByteToTchar.Add(0);
				++i;
				continue;
			}
			const int32 Len = FMath::Max(1, SequenceLength(Original, i));
			const int32 Units = Len == 4 ? 2 : 1;
			for (int32 u = 0; u < Units; ++u) Out.TcharToByte.Add(i);
			for (int32 b = 0; b < Len; ++b) Out.ByteToTchar.Add(Tchar);
			Tchar += Units;
			i += Len;
			if (Original[i - 1] == '\n') Out.LineStarts.Add(i);
		}
		Out.ByteToTchar.Add(Tchar);
		Out.TcharToByte.Add(Original.Num());
		// Line ends exclude the "\n" and the "\r" of a CRLF pair: where text is appended to the line.
		Out.LineEnds.Reset();
		for (int32 Line = 0; Line < Out.LineStarts.Num(); ++Line)
		{
			int32 End = Out.LineStarts.IsValidIndex(Line + 1) ? Out.LineStarts[Line + 1] - 1 : Original.Num();
			if (End > Out.LineStarts[Line] && Original[End - 1] == '\r') --End;
			Out.LineEnds.Add(End);
		}
	}
}

FString FNodeLangValue::ToImportText() const
{
	if (Kind == ENodeLangValueKind::Bool) return bBool ? TEXT("True") : TEXT("False");
	return Text;
}

FNodeLangLocation FNodeLangValue::LocationAt(const int32 Utf8Offset) const
{
	const FTCHARToUTF8 Utf8(*Text, Text.Len());
	const int32 Stop = FMath::Clamp(Utf8Offset, 0, static_cast<int32>(Utf8.Length()));
	FNodeLangLocation Out{ Line, ByteColumn };
	for (int32 I = 0; I < Stop; ++I)
	{
		if (Utf8.Get()[I] == '\n') { ++Out.Line; Out.ByteColumn = 1; }
		else ++Out.ByteColumn;
	}
	return Out;
}

FString FNodeLang::ResolveObjectPath(const FString& Path)
{
	int32 Slash = INDEX_NONE;
	if (!Path.FindLastChar(TEXT('/'), Slash) || Slash == Path.Len() - 1) return Path;
	const FString Leaf = Path.Mid(Slash + 1);
	if (Leaf.Contains(TEXT("."))) return Path;
	return Path + TEXT(".") + Leaf;
}

const FNodeLangDecl* FNodeLangDocument::Find(const FStringView Name) const
{
	return Decls.FindByPredicate([Name](const FNodeLangDecl& D) { return D.Kind != ENodeLangDeclKind::Anonymous && FStringView(D.Name).Equals(Name, ESearchCase::CaseSensitive); });
}

bool FNodeLangWriter::IsIdent(const FString& S) { return NodeLangPrivate::WriteIsIdent(S); }
bool FNodeLangWriter::IsNumber(const FString& S) { return NodeLangPrivate::WriteIsNumber(S); }
FString FNodeLangWriter::SanitizeIdent(const FString& Label) { return NodeLangPrivate::WriteSanitizeIdent(Label); }
FString FNodeLangWriter::Quote(const FString& S) { return NodeLangPrivate::WriteQuote(S); }
FString FNodeLangWriter::TrimFloatZeros(const FString& Exported) { return NodeLangPrivate::WriteTrimFloatZeros(Exported); }

FString FNodeLangWriter::LiteralFromExportText(const FString& Exported)
{
	// FString == ignores case; only the exact ExportText spellings of a bool are bools ("true" stays a string)
	if (Exported.Equals(TEXT("True"), ESearchCase::CaseSensitive)) return TEXT("true");
	if (Exported.Equals(TEXT("False"), ESearchCase::CaseSensitive)) return TEXT("false");
	// A number only when the NodeLang lexer reads it as one (FString::IsNumeric accepts "+5", "-", ".")
	if (NodeLangPrivate::WriteIsNumber(Exported)) return Exported;
	if (IsIdent(Exported)) return Exported;  // enum value
	return Quote(Exported);
}

bool FNodeLang::HasErrors(TConstArrayView<FNodeLangDiagnostic> Diags)
{
	return Algo::AnyOf(Diags, [](const FNodeLangDiagnostic& D) { return D.Severity == ENodeLangSeverity::Error; });
}

int32 FNodeLang::GetApiVersion()
{
	return NODELANG_API_VERSION_MAJOR * 1000 + NODELANG_API_VERSION_MINOR;
}

FString FNodeLangDiagnostic::ToString() const
{
	return FString::Printf(TEXT("%s:%d: %s: %s"), *File, Line, Severity == ENodeLangSeverity::Error ? TEXT("error") : TEXT("warning"), *Message);
}

int32 FNodeLangLineMap::Utf8ToTchar(const int32 ByteOffset) const
{
	return ByteToTchar.IsValidIndex(ByteOffset) ? ByteToTchar[ByteOffset] : INDEX_NONE;
}

int32 FNodeLangLineMap::TcharToUtf8(const int32 TcharOffset) const
{
	return TcharToByte.IsValidIndex(TcharOffset) ? TcharToByte[TcharOffset] : INDEX_NONE;
}

int32 FNodeLangLineMap::FileLineForBodyLine(const FNodeLangBody& Body, const int32 BodyRelativeLine) const
{
	return Body.bPresent && BodyRelativeLine >= 1 ? Body.BodyLine + BodyRelativeLine - 1 : 0;
}

int32 FNodeLangLineMap::LineStartByte(const int32 FileLine) const
{
	return LineStarts.IsValidIndex(FileLine - 1) ? LineStarts[FileLine - 1] : INDEX_NONE;
}

int32 FNodeLangLineMap::LineEndByte(const int32 FileLine) const
{
	return LineEnds.IsValidIndex(FileLine - 1) ? LineEnds[FileLine - 1] : INDEX_NONE;
}

bool FNodeLang::Parse(TConstArrayView<uint8> Utf8, const FString& File, FNodeLangDocument& Out, TArray<FNodeLangDiagnostic>& OutDiags)
{
	Out = FNodeLangDocument();
	const int32 FirstDiag = OutDiags.Num();
	const bool bBom = Utf8.Num() >= 3 && Utf8[0] == 0xEF && Utf8[1] == 0xBB && Utf8[2] == 0xBF;
	const int32 BomBytes = bBom ? 3 : 0;
	Out.bHadUtf8Bom = bBom;
	NodeLangPrivate::BuildLineMap(Utf8, BomBytes, Out.LineMap);

	const TConstArrayView<uint8> Body = Utf8.Slice(BomBytes, Utf8.Num() - BomBytes);
	const int32 Bad = NodeLangPrivate::FindInvalidUtf8(Body);
	if (Bad != INDEX_NONE)
	{
		const int32 Offset = Bad + BomBytes;
		int32 Line = Out.LineMap.LineStarts.Num();
		while (Line > 1 && Out.LineMap.LineStarts[Line - 1] > Offset) --Line;
		FNodeLangDiagnostic Diag;
		Diag.Message = TEXT("invalid UTF-8 (NodeLang source must be UTF-8)");
		Diag.File = File;
		Diag.Line = Line;
		Diag.ByteColumn = Offset - Out.LineMap.LineStarts[Line - 1] + 1;  // LineStarts[0] already skips the BOM
		Diag.Code = 3;  // NL0003: an unexpected character
		OutDiags.Add(MoveTemp(Diag));
		return false;
	}
	NodeLangPrivate::ParseAndConvert(Body, File, Out, OutDiags);
	for (int32 i = FirstDiag; i < OutDiags.Num(); ++i) if (OutDiags[i].Severity == ENodeLangSeverity::Error) return false;
	return true;
}

bool FNodeLang::Parse(const FString& Source, const FString& File, FNodeLangDocument& Out, TArray<FNodeLangDiagnostic>& OutDiags)
{
	// A U+FEFF at the start encodes to the three BOM bytes, so it takes the same path as a BOM-prefixed file.
	const FTCHARToUTF8 Utf8(*Source, Source.Len());
	return Parse(TConstArrayView<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length()), File, Out, OutDiags);
}

void FNodeLang::GetGrammarVersion(int32& OutMajor, int32& OutMinor)
{
	OutMajor = NODELANG_GRAMMAR_VERSION_MAJOR;
	OutMinor = NODELANG_GRAMMAR_VERSION_MINOR;
}

FString FNodeLang::MakeHeader(const FStringView Dialect, const int32 DialectVersion)
{
	FString Out = FString::Printf(TEXT("#! nodelang %d.%d"), NODELANG_GRAMMAR_VERSION_MAJOR, NODELANG_GRAMMAR_VERSION_MINOR);
	if (Dialect.IsEmpty()) return Out;
	Out += TEXT(" ");
	Out += Dialect;
	if (DialectVersion > 0) Out += FString::Printf(TEXT(" %d"), DialectVersion);
	return Out;
}

bool FNodeLang::CheckHeader(const FNodeLangDocument& Doc, const FNodeLangHeaderRule& Rule, const FString& File, TArray<FNodeLangDiagnostic>& OutDiags, int32* OutDialectVersion)
{
	if (OutDialectVersion) *OutDialectVersion = Rule.DefaultDialectVersion;
	auto Fail = [&](const FString& Message)
	{
		FNodeLangDiagnostic Diag;
		Diag.Message = Message;
		Diag.File = File;
		Diag.Line = 1;
		Diag.ByteColumn = 1;
		Diag.Code = 1;  // NL0001: header
		OutDiags.Add(MoveTemp(Diag));
		return false;
	};
	// The header the author should write: with the newest dialect version when the dialect has several.
	const FString Expected = MakeHeader(Rule.Dialect, Rule.MaxDialectVersion > 1 ? Rule.MaxDialectVersion : 0);
	const FNodeLangHeader& H = Doc.Header;
	if (!H.bPresent || H.Dialect.IsEmpty())
	{
		if (!Rule.bRequired) return true;
		return Fail(H.bPresent
			? FString::Printf(TEXT("the header names no dialect: expected '%s'"), *Expected)
			: FString::Printf(TEXT("missing header: expected '%s' on the first line"), *Expected));
	}
	if (!H.Dialect.Equals(Rule.Dialect, ESearchCase::IgnoreCase))
	{
		return Fail(FString::Printf(TEXT("wrong dialect '%s': expected '%s'"), *H.Dialect, *Expected));
	}
	auto Older = [](const int32 AMajor, const int32 AMinor, const int32 BMajor, const int32 BMinor) { return AMajor < BMajor || (AMajor == BMajor && AMinor < BMinor); };
	// Newer than the parser reads: FNodeLang::Parse already reported it (NL0001) and kept no declarations.
	if (Older(NODELANG_GRAMMAR_VERSION_MAJOR, NODELANG_GRAMMAR_VERSION_MINOR, H.Major, H.Minor)) return false;
	if (Older(H.Major, H.Minor, Rule.MinGrammarMajor, Rule.MinGrammarMinor))
	{
		return Fail(FString::Printf(TEXT("unsupported NodeLang version %d.%d for dialect '%s': expected %d.%d or newer (this parser reads up to %d.%d)"),
			H.Major, H.Minor, *Rule.Dialect, Rule.MinGrammarMajor, Rule.MinGrammarMinor, NODELANG_GRAMMAR_VERSION_MAJOR, NODELANG_GRAMMAR_VERSION_MINOR));
	}
	const int32 Version = H.DialectVersion > 0 ? H.DialectVersion : Rule.DefaultDialectVersion;
	if (Version < Rule.MinDialectVersion || Version > Rule.MaxDialectVersion)
	{
		return Fail(Rule.MinDialectVersion == Rule.MaxDialectVersion
			? FString::Printf(TEXT("unsupported version %d of dialect '%s': expected %d"), Version, *Rule.Dialect, Rule.MinDialectVersion)
			: FString::Printf(TEXT("unsupported version %d of dialect '%s': expected %d to %d"), Version, *Rule.Dialect, Rule.MinDialectVersion, Rule.MaxDialectVersion));
	}
	if (OutDialectVersion) *OutDialectVersion = Version;
	return true;
}

bool FNodeLang::CheckHeader(const FNodeLangDocument& Doc, const FStringView Dialect, const int32 Major, const int32 Minor, const FString& File, TArray<FNodeLangDiagnostic>& OutDiags)
{
	FNodeLangHeaderRule Rule{ FString(Dialect) };
	Rule.MinGrammarMajor = Major;
	Rule.MinGrammarMinor = Minor;
	return CheckHeader(Doc, Rule, File, OutDiags);
}
