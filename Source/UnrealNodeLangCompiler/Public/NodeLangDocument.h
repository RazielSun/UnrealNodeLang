// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"

#include "NodeLangVersion.h"

// Unreal mirror of a parsed NodeLang document (UnrealNodeLangCompiler module). Plain structs, no reflection and no
// standard-library types. Lines and columns are one-based.

/** A one-based source position; Line 0 = unknown (e.g. a positional argument has no key location). */
struct FNodeLangLocation
{
	int32 Line = 0;
	int32 ByteColumn = 0;  // one-based UTF-8 byte column

	bool IsSet() const { return Line > 0; }
};

enum class ENodeLangSeverity : uint8
{
	Error,
	Warning,
};

struct FNodeLangDiagnostic
{
	ENodeLangSeverity Severity = ENodeLangSeverity::Error;
	FString Message;
	FString File;
	int32 Line = 0;        // one-based
	int32 ByteColumn = 0;  // one-based, counted in UTF-8 bytes from the start of the line
	/** API 2.1: the stable envelope code, 1-4 = NL0001-NL0004 (GRAMMAR.md), chosen where the error is raised:
	 *  1 header (also CheckHeader), 2 unterminated text, 3 unexpected character (also invalid UTF-8), 4 other grammar. */
	int32 Code = 0;

	/** "<file>:<line>: error: <message>", the format the commandlet prints. */
	UNREALNODELANGCOMPILER_API FString ToString() const;
};

/** One per library value kind (nodelang::ValueKind), in the same order. Expr..Path are grammar 0.5 (API 2.4): shapes
 *  the parser recognises without a schema; the dialect decides where each is allowed. */
enum class ENodeLangValueKind : uint8
{
	Ident,   // bare word, optionally `node.Pin`: a reference or an enum/name literal; the dialect decides
	Number,  // Text keeps the raw spelling, Number holds the parsed value
	String,  // Text is unescaped
	Bool,    // Text is true/false, bBool holds the value
	Expr,    // G1: more than one token, unquoted; Text is the source (e.g. an NLX expression)
	Tuple,   // G5: (1, 2, 3); Items are Numbers; Text is the source
	List,    // G5: [a, b]; Items; Text is the source
	Map,     // G5: {k: v}; Keys[i] names Items[i]; Text is the source
	Path,    // G5: /Game/A/B as written; FNodeLang::ResolveObjectPath gives /Game/A/B.B
};

struct FNodeLangValue
{
	ENodeLangValueKind Kind = ENodeLangValueKind::Ident;
	FString Text;
	double Number = 0;
	bool bBool = false;
	FString RefNode;  // Ident: part before the first '.'
	FString RefPin;   // Ident: part after the first '.'
	int32 Line = 0;
	int32 ByteColumn = 0;  // one-based UTF-8 byte column of the value's first byte (a string includes its opening quote)
	TArray<FNodeLangValue> Items;  // Tuple, List, Map
	TArray<FString> Keys;          // Map: one per item

	bool IsIdent() const { return Kind == ENodeLangValueKind::Ident; }
	bool IsComposite() const { return Kind == ENodeLangValueKind::Tuple || Kind == ENodeLangValueKind::List || Kind == ENodeLangValueKind::Map; }
	/** API 2.4: file location of a UTF-8 byte offset into Text, for mapping a diagnostic inside an Expr (an NLX error
	 *  column) back to the file. Offsets past a line break inside a multi-line Expr move to the next line. */
	UNREALNODELANGCOMPILER_API FNodeLangLocation LocationAt(int32 Utf8Offset) const;
	/** `_` in a positional slot: "no input here". */
	bool IsEmptySlot() const { return Kind == ENodeLangValueKind::Ident && Text == TEXT("_"); }
	FNodeLangLocation GetLocation() const { return { Line, ByteColumn }; }
	/** Text as Unreal ImportText expects it: strings unquoted, bools True/False, numbers and idents as written. */
	UNREALNODELANGCOMPILER_API FString ToImportText() const;
};

struct FNodeLangArg
{
	FString Name;  // empty = positional
	FNodeLangValue Value;
	int32 Line = 0;
	FNodeLangLocation Location;      // start of the whole argument
	FNodeLangLocation NameLocation;  // the key; unset for positional arguments

	bool IsNamed() const { return !Name.IsEmpty(); }
};

/** A verbatim `"""` body. Text is dedented by the closing fence; every line ends with '\n'. */
struct FNodeLangBody
{
	bool bPresent = false;
	FString Language;  // the library has no body language marker, so this stays empty until it grows one
	FString Text;
	int32 BodyLine = 0;  // file line of the first body line
	int32 Indent = 0;    // bytes of indentation removed from every body line (the closing fence's), for file columns
};

/** `name = Callee(args) """ body """`, an anonymous `Callee(args) { ... }` or an edge `Name -> To (args)`. */
enum class ENodeLangDeclKind : uint8
{
	Node,
	Anonymous,
	Edge,
};

struct FNodeLangDecl
{
	ENodeLangDeclKind Kind = ENodeLangDeclKind::Node;
	FString Name;    // Edge: the source
	FString Callee;  // empty for edges
	FString To;      // Edge only
	TArray<FNodeLangArg> Args;
	FNodeLangBody Body;
	TArray<FNodeLangDecl> Children;
	/** API 2.4 (G7): the `##` doc lines directly above, joined by '\n'; empty when there are none. */
	FString Doc;
	int32 Line = 0;
	/** `@pos(x, y)` editor layout hint; dialects without a canvas should reject it. */
	TOptional<FVector2D> Pos;
	FNodeLangLocation Location;        // start of the declaration
	FNodeLangLocation NameLocation;    // Node: the name; Edge: the source
	FNodeLangLocation CalleeLocation;  // Node / Anonymous
	FNodeLangLocation ToLocation;      // Edge only
};

struct FNodeLangParam
{
	FString Name;
	FNodeLangValue Type;
	TOptional<FNodeLangValue> Value;
	int32 Line = 0;
	FNodeLangLocation Location;
};

struct FNodeLangPin
{
	FString Name;
	FNodeLangValue Type;
	FString Label;
	int32 Line = 0;
	FNodeLangLocation Location;
};

struct FNodeLangOutput
{
	FNodeLangValue Source;
	FString Pin;
	int32 Line = 0;
	FNodeLangLocation Location;
};

/** `#! nodelang <Major>.<Minor> [Dialect [DialectVersion]]`. Major.Minor is the GRAMMAR version (how the text is read);
 *  DialectVersion (API 2.3) is the dialect's own version (what the dialect means by it). Check it with
 *  FNodeLang::CheckHeader(Doc, FNodeLangHeaderRule, ...). */
struct FNodeLangHeader
{
	bool bPresent = false;
	int32 Major = 0;
	int32 Minor = 0;
	FString Dialect;
	/** API 2.3: the optional fourth field; 0 = not written (FNodeLangHeaderRule::DefaultDialectVersion applies). */
	int32 DialectVersion = 0;
};

/** Byte/TCHAR and line mapping over the ORIGINAL buffer: byte offsets include a leading UTF-8 BOM, TCHAR offsets
 *  index the decoded text without it (BOM bytes map to 0). */
struct UNREALNODELANGCOMPILER_API FNodeLangLineMap
{
	int32 Utf8ToTchar(int32 ByteOffset) const;
	int32 TcharToUtf8(int32 TcharOffset) const;
	/** File line (one-based) of a one-based body-relative line; 0 when the body is absent or the line < 1. */
	int32 FileLineForBodyLine(const FNodeLangBody& Body, int32 BodyRelativeLine) const;
	/** Byte offset of the first byte of a one-based file line; INDEX_NONE when out of range. */
	int32 LineStartByte(int32 FileLine) const;
	/** Byte offset just before the line's "\n" or "\r\n": where text is appended to the line. INDEX_NONE when out of range. */
	int32 LineEndByte(int32 FileLine) const;
	int32 NumLines() const { return LineStarts.Num(); }

	// Filled by FNodeLang::Parse.
	TArray<int32> LineStarts;   // byte offset of each line start, original buffer
	TArray<int32> LineEnds;     // byte offset of each line end (before its line break), original buffer
	TArray<int32> ByteToTchar;  // size NumBytes + 1
	TArray<int32> TcharToByte;  // size NumTchars + 1
	int32 NumBytes = 0;
};

struct FNodeLangDocument
{
	FNodeLangHeader Header;
	TArray<FNodeLangDecl> Decls;
	TArray<FNodeLangParam> Params;
	TArray<FNodeLangPin> InputPins;
	TArray<FNodeLangPin> OutputPins;
	TArray<FNodeLangOutput> Outputs;
	FNodeLangLineMap LineMap;
	bool bHadUtf8Bom = false;

	/** First top-level declaration with this name (Node or Edge source), or null. */
	UNREALNODELANGCOMPILER_API const FNodeLangDecl* Find(FStringView Name) const;
};

/** Helpers for writing canonical NodeLang text (exporters). Same rules as the parser (the library's `write`). */
struct UNREALNODELANGCOMPILER_API FNodeLangWriter
{
	/** A bare identifier the parser reads back as one (0.4: kebab-case allowed, keywords excluded). */
	static bool IsIdent(const FString& S);
	/** Valid identifier from an arbitrary label: "Bounding Shape" -> BoundingShape, "1st" -> _1st. */
	static FString SanitizeIdent(const FString& Label);
	/** Quoted string literal with \" \\ \n \t escapes. */
	static FString Quote(const FString& S);
	/** API 2.3: a NUMBER token of the grammar (`-1.5`, `.5`, `2e3`; not `+5`, `-`, `.`). */
	static bool IsNumber(const FString& S);
	/** "(X=2000.000000,Y=0.500000)" -> "(X=2000,Y=0.5)"; numbers inside quotes (escapes honoured) and identifiers untouched.
	 *  For numeric export text only: a string or name exported with PPF_None has no quotes to protect it. */
	static FString TrimFloatZeros(const FString& Exported);
	/** A literal for text from FProperty::ExportText: exactly True/False -> true/false, grammar numbers and identifiers
	 *  bare, the rest quoted. A string or name property should be written with Quote instead: its value is text. */
	static FString LiteralFromExportText(const FString& Exported);
};
