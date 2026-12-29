// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "NodeLangInternal.h"

THIRD_PARTY_INCLUDES_START
#include "nodelang/nodelang.hpp"
THIRD_PARTY_INCLUDES_END

// nodelang (std-only) -> Unreal types. The library is never exposed across the module boundary.
namespace NodeLangPrivate
{
	namespace nl = NODELANG_NAMESPACE;
	static_assert(nl::supported_major == NODELANG_GRAMMAR_VERSION_MAJOR && nl::supported_minor == NODELANG_GRAMMAR_VERSION_MINOR,
		"NODELANG_GRAMMAR_VERSION_* (NodeLangVersion.h) must match the nodelang library's supported_major / supported_minor");

	namespace FNodeLangConvert
	{
		FString Str(const std::string& S)
		{
			const FUTF8ToTCHAR Conv(S.data(), static_cast<int32>(S.size()));  // not NUL-terminated: use the length
			return FString(Conv.Length(), Conv.Get());
		}

		std::string Utf8(const FString& S)
		{
			const FTCHARToUTF8 Conv(*S, S.Len());
			return std::string(Conv.Get(), static_cast<size_t>(Conv.Length()));
		}

		FNodeLangLocation Loc(const nl::Span& S)
		{
			// A span the parser never filled (positional key, missing To) keeps start == end == 0 and line 1; an empty span
			// at offset 0 is never a real token, so report it as unset.
			if (S.start == 0 && S.end == 0) return FNodeLangLocation();
			return { static_cast<int32>(S.line), static_cast<int32>(S.column) };
		}

		FNodeLangValue ConvertValue(const nl::Value& V)
		{
			FNodeLangValue R;
			switch (V.kind)
			{
			case nl::ValueKind::Number: R.Kind = ENodeLangValueKind::Number; break;
			case nl::ValueKind::String: R.Kind = ENodeLangValueKind::String; break;
			case nl::ValueKind::Bool: R.Kind = ENodeLangValueKind::Bool; break;
			case nl::ValueKind::Ident: R.Kind = ENodeLangValueKind::Ident; break;
			case nl::ValueKind::Expr: R.Kind = ENodeLangValueKind::Expr; break;
			case nl::ValueKind::Tuple: R.Kind = ENodeLangValueKind::Tuple; break;
			case nl::ValueKind::List: R.Kind = ENodeLangValueKind::List; break;
			case nl::ValueKind::Map: R.Kind = ENodeLangValueKind::Map; break;
			case nl::ValueKind::Path: R.Kind = ENodeLangValueKind::Path; break;
			}
			for (const nl::Value& Item : V.items) R.Items.Add(ConvertValue(Item));
			for (const std::string& Key : V.keys) R.Keys.Add(Str(Key));
			R.Text = Str(V.text);
			R.RefNode = Str(V.ref_node);
			R.RefPin = Str(V.ref_pin);
			R.Line = static_cast<int32>(V.span.line);
			R.ByteColumn = static_cast<int32>(V.span.column);
			// The library's value, parsed independently of the C locale (FCString::Atod reads "0.5" as 0 under a
			// comma-decimal LC_NUMERIC).
			if (R.Kind == ENodeLangValueKind::Number) R.Number = V.number;
			if (R.Kind == ENodeLangValueKind::Bool) R.bBool = V.text == "true";
			return R;
		}

		FNodeLangDecl ConvertDecl(const nl::Statement& S)
		{
			FNodeLangDecl D;
			D.Kind = S.kind == nl::StatementKind::Edge ? ENodeLangDeclKind::Edge
				: S.kind == nl::StatementKind::Anonymous ? ENodeLangDeclKind::Anonymous : ENodeLangDeclKind::Node;
			D.Name = Str(S.name);
			D.Callee = Str(S.type);
			D.To = Str(S.to);
			D.Line = static_cast<int32>(S.span.line);
			D.Location = Loc(S.span);
			if (!S.name.empty()) D.NameLocation = Loc(S.name_span);
			if (!S.type.empty()) D.CalleeLocation = Loc(S.type_span);
			if (!S.to.empty()) D.ToLocation = Loc(S.to_span);
			if (S.pos) D.Pos = FVector2D(S.pos->first, S.pos->second);
			for (const nl::Arg& A : S.args)
			{
				FNodeLangArg Arg;
				Arg.Name = Str(A.key);
				Arg.Value = ConvertValue(A.value);
				Arg.Line = static_cast<int32>(A.span.line);
				Arg.Location = Loc(A.span);
				if (!A.key.empty()) Arg.NameLocation = Loc(A.key_span);
				D.Args.Add(MoveTemp(Arg));
			}
			if (S.body)
			{
				D.Body.bPresent = true;
				D.Body.Text = Str(*S.body);
				D.Body.BodyLine = static_cast<int32>(S.body_span.line);
				D.Body.Indent = static_cast<int32>(S.body_indent);
			}
			D.Doc = Str(S.doc);
			for (const nl::Statement& C : S.children) D.Children.Add(ConvertDecl(C));
			return D;
		}

		void ConvertPins(const std::vector<nl::PinDecl>& In, TArray<FNodeLangPin>& Out)
		{
			for (const nl::PinDecl& P : In)
			{
				FNodeLangPin R;
				R.Name = Str(P.name);
				R.Type = ConvertValue(P.type);
				R.Label = Str(P.label);
				R.Line = static_cast<int32>(P.span.line);
				R.Location = Loc(P.span);
				Out.Add(MoveTemp(R));
			}
		}

		void ConvertDeclarations(const nl::Document& D, FNodeLangDocument& Out)
		{
			for (const nl::Statement& S : D.statements) Out.Decls.Add(ConvertDecl(S));
			for (const nl::ParamDecl& P : D.params)
			{
				FNodeLangParam R;
				R.Name = Str(P.name);
				R.Type = ConvertValue(P.type);
				if (P.value) R.Value = ConvertValue(*P.value);
				R.Line = static_cast<int32>(P.span.line);
				R.Location = Loc(P.span);
				Out.Params.Add(MoveTemp(R));
			}
			ConvertPins(D.input_pins, Out.InputPins);
			ConvertPins(D.output_pins, Out.OutputPins);
			for (const nl::Output& O : D.outputs)
			{
				FNodeLangOutput R;
				R.Source = ConvertValue(O.source);
				R.Pin = Str(O.pin);
				R.Line = static_cast<int32>(O.span.line);
				R.Location = Loc(O.span);
				Out.Outputs.Add(MoveTemp(R));
			}
		}
	}

	using namespace FNodeLangConvert;

	void ParseAndConvert(TConstArrayView<uint8> Utf8, const FString& File, FNodeLangDocument& Out, TArray<FNodeLangDiagnostic>& OutDiags)
	{
		const nl::Document D = nl::parse(std::string_view(reinterpret_cast<const char*>(Utf8.GetData()), static_cast<size_t>(Utf8.Num())));
		if (D.header.present)
		{
			Out.Header.bPresent = true;
			Out.Header.Major = D.header.major;
			Out.Header.Minor = D.header.minor;
			Out.Header.Dialect = Str(D.header.dialect);
			Out.Header.DialectVersion = D.header.dialect_version;
		}
		ConvertDeclarations(D, Out);
		for (const nl::Diag& G : D.diags)
		{
			FNodeLangDiagnostic R;
			R.Severity = G.error ? ENodeLangSeverity::Error : ENodeLangSeverity::Warning;
			R.Message = Str(G.message);
			R.File = File;
			R.Line = static_cast<int32>(G.span.line);
			R.ByteColumn = static_cast<int32>(G.span.column);
			R.Code = static_cast<int32>(G.code);
			OutDiags.Add(MoveTemp(R));
		}
	}

	bool WriteIsIdent(const FString& S) { return nl::write::is_ident(Utf8(S)); }
	bool WriteIsNumber(const FString& S) { return nl::write::is_number(Utf8(S)); }
	FString WriteSanitizeIdent(const FString& S) { return Str(nl::write::sanitize_ident(Utf8(S))); }
	FString WriteQuote(const FString& S) { return Str(nl::write::quote(Utf8(S))); }
	FString WriteTrimFloatZeros(const FString& S) { return Str(nl::write::trim_float_zeros(Utf8(S))); }
}
