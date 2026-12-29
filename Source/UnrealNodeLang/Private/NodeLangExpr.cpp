// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "NodeLangExpr.h"

#include "Misc/ByteSwap.h"
#include "Serialization/CustomVersion.h"

THIRD_PARTY_INCLUDES_START
#include "nodelang/nlx.hpp"
THIRD_PARTY_INCLUDES_END

#include <atomic>
#include <string>

DEFINE_LOG_CATEGORY_STATIC(LogNodeLang, Log, All);

const FGuid FNodeLangCustomVersion::GUID(0x6C50B298, 0x1EB0466F, 0x9617D88D, 0x93CAE33D);
static FCustomVersionRegistration GRegisterNodeLangCustomVersion(FNodeLangCustomVersion::GUID, FNodeLangCustomVersion::LatestVersion, TEXT("NodeLang"));

namespace NodeLangExprPrivate
{
	namespace nx = NODELANG_NAMESPACE::nlx;

	// The evaluation view points straight at the reflected arrays, so the layouts must match the library's structs.
	static_assert(sizeof(FNodeLangExprOp) == sizeof(nx::op) && alignof(FNodeLangExprOp) == alignof(nx::op), "op layout");
	static_assert(sizeof(FNodeLangExprValue) == sizeof(nx::value) && alignof(FNodeLangExprValue) == alignof(nx::value), "value layout");
	static_assert(STRUCT_OFFSET(FNodeLangExprOp, Code) == offsetof(nx::op, code) && STRUCT_OFFSET(FNodeLangExprOp, A) == offsetof(nx::op, a)
		&& STRUCT_OFFSET(FNodeLangExprOp, B) == offsetof(nx::op, b) && STRUCT_OFFSET(FNodeLangExprOp, SpanOffset) == offsetof(nx::op, where), "op fields");
	static_assert(STRUCT_OFFSET(FNodeLangExprValue, Type) == offsetof(nx::value, kind) && STRUCT_OFFSET(FNodeLangExprValue, B) == offsetof(nx::value, b)
		&& STRUCT_OFFSET(FNodeLangExprValue, N) == offsetof(nx::value, n) && STRUCT_OFFSET(FNodeLangExprValue, Id) == offsetof(nx::value, id), "value fields");
	static_assert(static_cast<uint8>(ENodeLangExprType::List) == static_cast<uint8>(nx::type_kind::list)
		&& static_cast<uint8>(ENodeLangExprType::None) == static_cast<uint8>(nx::type_kind::none)
		&& static_cast<uint8>(ENodeLangExprType::Enum) == static_cast<uint8>(nx::type_kind::enum_), "type order");

	std::string Utf8(FStringView S)
	{
		const FTCHARToUTF8 Conv(S.GetData(), S.Len());
		return std::string(Conv.Get(), static_cast<size_t>(Conv.Length()));
	}

	FString FromUtf8(const std::string& S)
	{
		const FUTF8ToTCHAR Conv(S.data(), static_cast<int32>(S.size()));
		return FString(Conv.Length(), Conv.Get());
	}

	nx::type ToLib(const FNodeLangTypeDesc& D)
	{
		nx::type T;
		T.kind = static_cast<nx::type_kind>(D.Type);
		T.enum_id = static_cast<uint16_t>(FMath::Max(0, D.EnumId));  // only read for enum types, which IsValidType checked
		T.elem = D.Type == ENodeLangExprType::List ? static_cast<nx::type_kind>(D.Element) : nx::type_kind::none;
		T.optional = D.bOptional;
		return T;
	}

	/**
	 * The Unreal-side identity of an environment: FNV-1a 64 over the canonical text with ASCII letters folded to lower case.
	 * Environments are built from FNames, and a cooked game (no WITH_CASE_PRESERVING_NAME) returns whichever spelling of a
	 * name was registered first in the process, so the library's case-sensitive hash would differ from the editor's and
	 * reject every imported expression. FName identity is case-insensitive already, so folding loses nothing.
	 */
	/** Slots, enum ids and function ids are 16-bit in the bytecode and the library environment. */
	constexpr int32 MaxDeclarations = 1 << 16;
	/** A call's argument count is 8-bit (nx::op::b <= 255 for opcode::call). */
	constexpr int32 MaxParams = 255;

	bool UsesEnum(const FNodeLangTypeDesc& D)
	{
		return D.Type == ENodeLangExprType::Enum || (D.Type == ENodeLangExprType::List && D.Element == ENodeLangExprType::Enum);
	}

	/** An enum type must name a declared enum: INDEX_NONE (the default) or a stale id would otherwise become enum 0. */
	bool IsValidType(const FNodeLangTypeDesc& D, const nx::environment& Env)
	{
		return !UsesEnum(D) || (D.EnumId >= 0 && D.EnumId < static_cast<int32>(Env.enums.size()));
	}

	bool SameParams(const std::vector<nx::env_parameter>& A, const std::vector<nx::env_parameter>& B)
	{
		if (A.size() != B.size()) return false;
		for (size_t I = 0; I < A.size(); ++I)
		{
			if (A[I].t != B[I].t || A[I].literal_string != B[I].literal_string || A[I].required_string != B[I].required_string) return false;
		}
		return true;
	}

	uint64 FoldedHash(const nx::environment& Env)
	{
		const std::string Canonical = nx::environment_canonical(Env);
		uint64 Hash = 14695981039346656037ull;
		for (const char C : Canonical)
		{
			const uint8 Byte = static_cast<uint8>(C >= 'A' && C <= 'Z' ? C - 'A' + 'a' : C);
			Hash ^= Byte;
			Hash *= 1099511628211ull;
		}
		return Hash;
	}

	// ---- compact serialization -------------------------------------------------------------------------------

	enum ECompactFlags : uint8
	{
		HasSource = 1 << 0,  // editor data: the expression text
		HasSpans = 1 << 1,   // editor data: op spans (they point into the text)
		HadSource = 1 << 2,  // API 2.3: the text was not empty, written in cooked data too (IsSet agrees there);
		                     // older builds ignore the bit, older data lacks it (then only ops make IsSet true in a cooked game)
	};

	/** Upper bound for counts read from an archive, so a corrupt asset fails instead of allocating gigabytes. */
	constexpr int32 MaxCount = 1 << 20;
	/** nx::program::max_stack is 16-bit; callers size their stack from MaxStack, so a corrupt value must not reach them. */
	constexpr int32 MaxStackLimit = 0xFFFF;

	bool ReadCount(FArchive& Ar, int32& Count)
	{
		Ar << Count;
		if (Count < 0 || Count > MaxCount)
		{
			Ar.SetError();
			return false;
		}
		return true;
	}

	/** Bytes left in a loading archive, or -1 when the archive does not know its size. */
	int64 Remaining(FArchive& Ar)
	{
		const int64 Total = Ar.TotalSize(), At = Ar.Tell();
		return Total >= 0 && At >= 0 && At <= Total ? Total - At : -1;
	}

	/** An FString in the engine's layout (int32 count with its terminator, negative = UTF-16), with the count checked
	 *  against MaxCount and the archive's size before anything is allocated. */
	bool ReadString(FArchive& Ar, FString& Out)
	{
		Out.Reset();
		int32 SaveNum = 0;
		Ar << SaveNum;
		if (Ar.IsError() || SaveNum == MIN_int32) { Ar.SetError(); return false; }
		const bool bUtf16 = SaveNum < 0;
		const int32 Chars = bUtf16 ? -SaveNum : SaveNum;
		const int64 Bytes = static_cast<int64>(Chars) * (bUtf16 ? 2 : 1);
		const int64 Left = Remaining(Ar);
		if (Chars > MaxCount || (Left >= 0 && Bytes > Left)) { Ar.SetError(); return false; }
		if (Chars == 0) return true;
		TArray<uint8> Buffer;
		Buffer.SetNumUninitialized(static_cast<int32>(Bytes));
		Ar.Serialize(Buffer.GetData(), Bytes);
		if (Ar.IsError()) return false;
		if (bUtf16)
		{
			TArray<UTF16CHAR> Units;
			Units.SetNumUninitialized(Chars);
			FMemory::Memcpy(Units.GetData(), Buffer.GetData(), Bytes);
			if (Ar.IsByteSwapping()) for (UTF16CHAR& U : Units) U = static_cast<UTF16CHAR>(ByteSwap(static_cast<uint16>(U)));
			Units.Last() = 0;
			Out = FString(StringCast<TCHAR>(Units.GetData()).Get());
		}
		else
		{
			Buffer.Last() = 0;
			Out = FString(reinterpret_cast<const ANSICHAR*>(Buffer.GetData()));
		}
		return true;
	}

	/** Type byte, then only the field that type uses. The other fields read back as the library's defaults. */
	void SerializeValue(FArchive& Ar, FNodeLangExprValue& Value)
	{
		uint8 Type = static_cast<uint8>(Value.Type);
		Ar << Type;
		if (Ar.IsLoading())
		{
			Value = FNodeLangExprValue();
			Value.Id = 0;
			Value.Type = static_cast<ENodeLangExprType>(Type);
		}
		switch (Value.Type)
		{
		case ENodeLangExprType::Bool: { uint8 B = Value.B ? 1 : 0; Ar << B; Value.B = B != 0; break; }
		case ENodeLangExprType::Number: Ar << Value.N; break;
		case ENodeLangExprType::String: case ENodeLangExprType::Name: case ENodeLangExprType::Enum: case ENodeLangExprType::Ref: Ar << Value.Id; break;
		default: break;
		}
	}
}

using namespace NodeLangExprPrivate;

struct FNodeLangEnvironmentImpl
{
	FNodeLangEnvironmentImpl() { Env.case_insensitive_names = true; }  // FName identity (API 2.2)

	nx::environment Env;
	TSet<FName> Names;             // declared names (FName identity: case-insensitive, like the folded hash)
	TSet<FName> Enums;             // declared enum names
	TMap<FName, TArray<int32, TInlineAllocator<2>>> Overloads;   // function ids by name
	TArray<FString> Errors;
	TArray<FString> Warnings;   // Declarations NLX text cannot reach (kept: slots and the hash do not change)
	// The canonical text is rebuilt only after a change. Lazily filled from const GetHash(); the atomics make
	// concurrent readers safe (they compute the same value).
	mutable std::atomic<bool> bHashValid{ false };
	mutable std::atomic<uint64> Hash{ 0 };

	void Changed() { bHashValid.store(false, std::memory_order_release); }

	int32 Reject(FString Message, const bool bProgrammerError)
	{
		// A programmer error (an id that was never returned, a 16-bit overflow) also ensures; duplicates usually come from
		// data (configs, assets), so they are only reported.
		if (bProgrammerError) ensureAlwaysMsgf(false, TEXT("NodeLang environment: %s"), *Message);
		Errors.Add(MoveTemp(Message));
		return INDEX_NONE;
	}

	/** False (rejected, with an ensure) when an enum type does not name a declared enum. */
	bool CheckType(const FNodeLangTypeDesc& D, const TCHAR* What, const FName Name)
	{
		if (IsValidType(D, Env)) return true;
		Reject(FString::Printf(TEXT("%s '%s': enum id %d is not an AddEnum result (%d enums declared)"), What, *Name.ToString(), D.EnumId,
			static_cast<int32>(Env.enums.size())), true);
		return false;
	}
};

const void* FNodeLangEnvironmentAccess::GetLibraryEnvironment(const FNodeLangEnvironment& E)
{
	return &E.Impl->Env;
}

FNodeLangEnvironment::FNodeLangEnvironment() : Impl(MakeUnique<FNodeLangEnvironmentImpl>()) {}
FNodeLangEnvironment::~FNodeLangEnvironment() = default;

FNodeLangEnvironment::FNodeLangEnvironment(FNodeLangEnvironment&& Other) : Impl(MoveTemp(Other.Impl))
{
	Other.Impl = MakeUnique<FNodeLangEnvironmentImpl>();
}

FNodeLangEnvironment& FNodeLangEnvironment::operator=(FNodeLangEnvironment&& Other)
{
	if (this != &Other)
	{
		Impl = MoveTemp(Other.Impl);
		Other.Impl = MakeUnique<FNodeLangEnvironmentImpl>();
	}
	return *this;
}

TConstArrayView<FString> FNodeLangEnvironment::GetErrors() const { return Impl->Errors; }
TConstArrayView<FString> FNodeLangEnvironment::GetWarnings() const { return Impl->Warnings; }

int32 FNodeLangEnvironment::AddName(FName Name, FNodeLangTypeDesc Type, bool bOptional)
{
	if (!Impl->CheckType(Type, TEXT("name"), Name)) return INDEX_NONE;
	if (static_cast<int32>(Impl->Env.names.size()) >= MaxDeclarations)
	{
		return Impl->Reject(FString::Printf(TEXT("name '%s': more than %d names (slots are 16-bit)"), *Name.ToString(), MaxDeclarations), true);
	}
	if (Impl->Names.Contains(Name)) return Impl->Reject(FString::Printf(TEXT("duplicate name '%s'"), *Name.ToString()), false);
	// An NLX name is [$] (letter|_) (letter|digit|_)* ('.' (letter|_) (letter|digit|_)*)*. Others are kept (slot order
	// and hash as declared) but no expression can write them: say so instead of an "unknown name" at the first use.
	{
		const FString S = Name.ToString();
		auto Start = [](const TCHAR C) { return (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || C == '_'; };
		auto Part = [&Start](const TCHAR C) { return Start(C) || (C >= '0' && C <= '9'); };
		int32 I = S.StartsWith(TEXT("$")) ? 1 : 0;
		bool bOk = I < S.Len();
		while (bOk && I < S.Len())
		{
			if (!Start(S[I])) { bOk = false; break; }
			while (++I < S.Len() && Part(S[I])) {}
			if (I < S.Len()) bOk = S[I] == '.' && ++I < S.Len();
		}
		if (!bOk) Impl->Warnings.Add(FString::Printf(TEXT("name '%s' cannot be written in NLX (letters, digits, '_' and dots; kebab-case reads as a subtraction): expressions cannot use it"), *S));
	}
	Impl->Names.Add(Name);
	nx::env_name N;
	N.name = Utf8(Name.ToString());
	Type.bOptional = Type.bOptional || bOptional;
	N.t = ToLib(Type);
	N.slot = static_cast<uint16_t>(Impl->Env.names.size());
	Impl->Env.names.push_back(std::move(N));
	Impl->Changed();
	return static_cast<int32>(Impl->Env.names.size() - 1);
}

int32 FNodeLangEnvironment::AddEnum(FName Name, TArrayView<const FName> Values)
{
	if (static_cast<int32>(Impl->Env.enums.size()) >= MaxDeclarations)
	{
		return Impl->Reject(FString::Printf(TEXT("enum '%s': more than %d enums (ids are 16-bit)"), *Name.ToString(), MaxDeclarations), true);
	}
	if (Impl->Enums.Contains(Name)) return Impl->Reject(FString::Printf(TEXT("duplicate enum '%s'"), *Name.ToString()), false);
	TSet<FName> Seen;
	for (const FName& V : Values)
	{
		bool bDuplicate = false;
		Seen.Add(V, &bDuplicate);
		if (bDuplicate) return Impl->Reject(FString::Printf(TEXT("enum '%s': duplicate value '%s'"), *Name.ToString(), *V.ToString()), false);
	}
	Impl->Enums.Add(Name);
	nx::env_enum E;
	E.name = Utf8(Name.ToString());
	for (const FName& V : Values) E.values.push_back(Utf8(V.ToString()));
	Impl->Env.enums.push_back(std::move(E));
	Impl->Changed();
	return static_cast<int32>(Impl->Env.enums.size() - 1);
}

int32 FNodeLangEnvironment::AddFunction(FName Name, TArrayView<const FNodeLangTypeDesc> Params, FNodeLangTypeDesc Result)
{
	TArray<FNodeLangFunctionParam, TInlineAllocator<8>> Wrapped;
	for (const FNodeLangTypeDesc& P : Params)
	{
		FNodeLangFunctionParam& W = Wrapped.AddDefaulted_GetRef();
		W.Type = P;
	}
	return AddFunctionOverload(Name, Wrapped, Result);
}

int32 FNodeLangEnvironment::AddFunctionOverload(FName Name, TArrayView<const FNodeLangFunctionParam> Params, FNodeLangTypeDesc Result)
{
	for (const FNodeLangFunctionParam& P : Params)
	{
		if (!Impl->CheckType(P.Type, TEXT("parameter of function"), Name)) return INDEX_NONE;
	}
	if (!Impl->CheckType(Result, TEXT("result of function"), Name)) return INDEX_NONE;
	if (Params.Num() > MaxParams)
	{
		return Impl->Reject(FString::Printf(TEXT("function '%s': %d parameters (at most %d)"), *Name.ToString(), Params.Num(), MaxParams), true);
	}
	if (static_cast<int32>(Impl->Env.functions.size()) >= MaxDeclarations)
	{
		return Impl->Reject(FString::Printf(TEXT("function '%s': more than %d functions (ids are 16-bit)"), *Name.ToString(), MaxDeclarations), true);
	}
	nx::env_function F;
	F.name = Utf8(Name.ToString());
	F.id = static_cast<uint16_t>(Impl->Env.functions.size());
	for (const FNodeLangFunctionParam& P : Params)
	{
		nx::env_parameter Q;
		Q.t = ToLib(P.Type);
		Q.literal_string = P.bLiteralString;
		Q.required_string = Utf8(P.RequiredString);
		F.params.push_back(std::move(Q));
	}
	F.result = ToLib(Result);
	const int32 Id = F.id;
	// Kept (ids stay stable, and the compiler reports every matching call as ambiguous), but reported.
	TArray<int32, TInlineAllocator<2>>& Ids = Impl->Overloads.FindOrAdd(Name);
	for (const int32 Earlier : Ids)
	{
		if (SameParams(Impl->Env.functions[Earlier].params, F.params))
		{
			Impl->Errors.Add(FString::Printf(TEXT("function '%s': overload %d has the same parameters as overload %d (calls are ambiguous, NLX0013)"),
				*Name.ToString(), Id, Earlier));
			break;
		}
	}
	Ids.Add(Id);
	Impl->Env.functions.push_back(std::move(F));
	Impl->Changed();
	return Id;
}

void FNodeLangEnvironment::SetDollarNames(bool bEnabled) { Impl->Env.dollar_names = bEnabled; Impl->Changed(); }
void FNodeLangEnvironment::SetWordCompareAliases(bool bEnabled) { Impl->Env.word_compare_aliases = bEnabled; Impl->Changed(); }
// Not part of the canonical text, so the cached hash stays valid.
void FNodeLangEnvironment::SetCaseInsensitiveNames(bool bEnabled) { Impl->Env.case_insensitive_names = bEnabled; }
bool FNodeLangEnvironment::IsCaseInsensitiveNames() const { return Impl->Env.case_insensitive_names; }
int32 FNodeLangEnvironment::NumFunctions() const { return static_cast<int32>(Impl->Env.functions.size()); }

uint64 FNodeLangEnvironment::GetHash() const
{
	if (Impl->bHashValid.load(std::memory_order_acquire)) return Impl->Hash.load(std::memory_order_relaxed);
	const uint64 Hash = FoldedHash(Impl->Env);
	Impl->Hash.store(Hash, std::memory_order_relaxed);
	Impl->bHashValid.store(true, std::memory_order_release);
	return Hash;
}
uint64 FNodeLangEnvironment::GetLibraryHash() const { return nx::environment_hash(Impl->Env); }
FString FNodeLangEnvironment::GetCanonical() const { return FromUtf8(nx::environment_canonical(Impl->Env)); }

int32 NodeLangBytecodeVersion() { return nx::bytecode_version; }

bool FNodeLangExpr::IsValid() const
{
	return BytecodeVersion == nx::bytecode_version && Ops.Num() > 0 && MaxStack > 0;
}

bool FNodeLangExpr::IsCompatible(uint64 EnvHash) const
{
	return IsValid() && EnvironmentHash == EnvHash;
}

bool FNodeLangExpr::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FNodeLangCustomVersion::GUID);
	// Saved before the compact form: let the engine read the tagged properties (the struct keeps them for exactly this).
	if (Ar.IsLoading() && Ar.CustomVer(FNodeLangCustomVersion::GUID) < FNodeLangCustomVersion::CompactExpr) return false;

	uint8 Flags = 0;
	if (!Ar.IsLoading() && !Ar.IsFilterEditorOnly())
	{
		Flags |= HasSpans;
		if (!Source.IsEmpty()) Flags |= HasSource;
	}
	if (!Ar.IsLoading() && (!Source.IsEmpty() || bHadSource)) Flags |= HadSource;
	Ar << Flags;
	if (Ar.IsLoading()) bHadSource = (Flags & (HadSource | HasSource)) != 0;
	Ar << BytecodeVersion;
	Ar << EnvironmentHash;
	uint8 Result = static_cast<uint8>(ResultType);
	Ar << Result;
	ResultType = static_cast<ENodeLangExprType>(Result);
	uint8 bOptional = bResultOptional ? 1 : 0;
	Ar << bOptional;
	bResultOptional = bOptional != 0;
	Ar << MaxStack;

	// A corrupt or truncated compact form leaves a default (empty) expression and the archive error, never a half-read one.
	auto Corrupt = [this, &Ar]()
	{
		Ar.SetError();
		*this = FNodeLangExpr();
		return true;
	};
	if (Ar.IsLoading() && (Ar.IsError() || MaxStack < 0 || MaxStack > MaxStackLimit || Result > static_cast<uint8>(ENodeLangExprType::List))) return Corrupt();

	int32 OpCount = Ops.Num();
	if (Ar.IsLoading())
	{
		// op: code(1) a(2) b(4) [spans(8)]
		const int64 Left = Remaining(Ar);
		if (!ReadCount(Ar, OpCount) || (Left >= 0 && static_cast<int64>(OpCount) * ((Flags & HasSpans) ? 15 : 7) > Left)) return Corrupt();
		Ops.SetNum(OpCount);
	}
	else Ar << OpCount;
	for (FNodeLangExprOp& Op : Ops)
	{
		Ar << Op.Code << Op.A << Op.B;
		if (Flags & HasSpans) Ar << Op.SpanOffset << Op.SpanLength;
		else if (Ar.IsLoading()) { Op.SpanOffset = 0; Op.SpanLength = 0; }
	}

	int32 ConstantCount = Constants.Num();
	if (Ar.IsLoading())
	{
		const int64 Left = Remaining(Ar);
		if (Ar.IsError() || !ReadCount(Ar, ConstantCount) || (Left >= 0 && ConstantCount > Left)) return Corrupt();
		Constants.SetNum(ConstantCount);
	}
	else Ar << ConstantCount;
	for (FNodeLangExprValue& Value : Constants) SerializeValue(Ar, Value);
	if (Ar.IsLoading() && Constants.ContainsByPredicate([](const FNodeLangExprValue& V) { return static_cast<uint8>(V.Type) > static_cast<uint8>(ENodeLangExprType::List); })) return Corrupt();

	if (Ar.IsLoading())
	{
		// The engine's TArray<FString> layout, read with bounded counts (a corrupt count must not allocate first).
		int32 StringCount = 0;
		const int64 Left = Remaining(Ar);
		if (Ar.IsError() || !ReadCount(Ar, StringCount) || (Left >= 0 && static_cast<int64>(StringCount) * 4 > Left)) return Corrupt();
		Strings.SetNum(StringCount);
		for (FString& S : Strings) if (!ReadString(Ar, S)) return Corrupt();
		if (Flags & HasSource) { if (!ReadString(Ar, Source)) return Corrupt(); }
		else Source.Reset();
		if (Ar.IsError()) return Corrupt();
	}
	else
	{
		// Never save what the loader rejects (it bounds every count and string length by MaxCount).
		const bool bTooLong = Strings.Num() > MaxCount || Strings.ContainsByPredicate([](const FString& S) { return S.Len() + 1 > MaxCount; })
			|| ((Flags & HasSource) && Source.Len() + 1 > MaxCount);
		if (bTooLong)
		{
			UE_LOG(LogNodeLang, Error, TEXT("%s: NLX program text over %d characters; not saved."), *Ar.GetArchiveName(), MaxCount);
			Ar.SetError();
			return true;
		}
		Ar << Strings;
		if (Flags & HasSource) Ar << Source;
	}
	return true;
}

namespace NodeLangExprPrivate { nx::program_view MakeView(const FNodeLangExpr& Expr, int32 ExtraStringCount); }

void FNodeLangExpr::PostSerialize(const FArchive& Ar)
{
	if (!Ar.IsLoading() || Ops.IsEmpty()) return;
	// Async loading serializes on several threads at once; remember the last archive by a hash in one atomic word
	// (a rare collision only skips a duplicate warning).
	static std::atomic<uint32> LastArchive{ 0 };
	const FString Name = Ar.GetArchiveName();
	const uint32 NameHash = GetTypeHash(Name) | 1u;  // never 0, the initial value
	if (BytecodeVersion == nx::bytecode_version)
	{
		// Verified once here; dispatch then trusts the structure. A bad blob is rejected, not run.
		std::string Why;
		if (nx::verify_structure(NodeLangExprPrivate::MakeView(*this, 0), Why)) return;
		*this = FNodeLangExpr();
		if (LastArchive.exchange(NameHash, std::memory_order_relaxed) == NameHash) return;
		UE_LOG(LogNodeLang, Warning, TEXT("%s: NLX program rejected at load (%hs). Reimport the asset."), *Name, Why.c_str());
		return;
	}
	// A program from another bytecode version never runs (BadProgram); say so once per archive instead of failing silently.
	if (LastArchive.exchange(NameHash, std::memory_order_relaxed) == NameHash) return;
	UE_LOG(LogNodeLang, Warning, TEXT("%s: NLX program with bytecode version %d; this build runs %d, so it evaluates to BadProgram. Reimport the asset."),
		*Name, BytecodeVersion, static_cast<int32>(nx::bytecode_version));
}

namespace NodeLangExprPrivate
{
	/** A stack-local view over the reflected arrays: no copies, no heap, no hidden state. */
	nx::program_view MakeView(const FNodeLangExpr& Expr, const int32 ExtraStringCount)
	{
		nx::program_view View;
		View.version = static_cast<uint16_t>(Expr.BytecodeVersion);
		View.env_hash = Expr.EnvironmentHash;
		View.result.kind = static_cast<nx::type_kind>(Expr.ResultType);
		View.result.optional = Expr.bResultOptional;
		View.ops = reinterpret_cast<const nx::op*>(Expr.Ops.GetData());
		View.op_count = static_cast<size_t>(Expr.Ops.Num());
		View.constants = reinterpret_cast<const nx::value*>(Expr.Constants.GetData());
		View.constant_count = static_cast<size_t>(Expr.Constants.Num());
		View.strings = nullptr;
		View.string_count = static_cast<size_t>(Expr.Strings.Num()) + static_cast<size_t>(FMath::Max(0, ExtraStringCount));
		View.max_stack = static_cast<uint16_t>(Expr.MaxStack);
		return View;
	}

	ENodeLangEvalStatus Evaluate(const FNodeLangExpr& Expr, const uint64 EnvironmentHash, const int32 FunctionCount, const void* Functions, const FNodeLangEvalContext& Context,
		FNodeLangExprValue& Out, int32& OutErrorOffset);
}

ENodeLangEvalStatus NodeLangEvaluateUnchecked(const FNodeLangExpr& Expr, const FNodeLangEvalContext& Context, FNodeLangExprValue& Out, int32& OutErrorOffset)
{
	return NodeLangExprPrivate::Evaluate(Expr, Context.EnvironmentHash, MAX_int32, nullptr, Context, Out, OutErrorOffset);
}

ENodeLangEvalStatus NodeLangEvaluate(const FNodeLangExpr& Expr, const FNodeLangEvalContext& Context, FNodeLangExprValue& Out, int32& OutErrorOffset)
{
	return NodeLangEvaluateUnchecked(Expr, Context, Out, OutErrorOffset);
}

ENodeLangEvalStatus NodeLangEvaluate(const FNodeLangExpr& Expr, const FNodeLangEnvironment& Environment, const FNodeLangEvalContext& Context,
	FNodeLangExprValue& Out, int32& OutErrorOffset)
{
	return NodeLangExprPrivate::Evaluate(Expr, Environment.GetHash(), Environment.NumFunctions(), &static_cast<const nx::environment*>(FNodeLangEnvironmentAccess::GetLibraryEnvironment(Environment))->functions, Context, Out, OutErrorOffset);
}

ENodeLangEvalStatus NodeLangExprPrivate::Evaluate(const FNodeLangExpr& Expr, const uint64 EnvironmentHash, const int32 FunctionCount, const void* Functions,
	const FNodeLangEvalContext& Context, FNodeLangExprValue& Out, int32& OutErrorOffset)
{
	OutErrorOffset = INDEX_NONE;
	if (!Expr.IsCompatible(EnvironmentHash)) return ENodeLangEvalStatus::BadProgram;

	struct FCallBridge
	{
		const FNodeLangEvalContext* Context;
		const FNodeLangExpr* Expr;
		int32 FunctionCount;
		const std::vector<nx::env_function>* Functions;  // null: no result-type check (NodeLangEvaluateUnchecked)

		static bool Thunk(void* User, uint16 Function, const nx::value* Args, uint8 ArgCount, nx::value& Result)
		{
			const FCallBridge& Bridge = *static_cast<const FCallBridge*>(User);
			if (!Bridge.Context->Callee || static_cast<int32>(Function) >= Bridge.FunctionCount) return false;
			// The arguments match the declaration (count and kinds; none only for an optional parameter) before the
			// host sees them, so a forged program cannot hand a callee values of another type.
			if (Bridge.Functions && Function < Bridge.Functions->size())
			{
				const std::vector<nx::env_parameter>& Params = (*Bridge.Functions)[Function].params;
				if (Params.size() != ArgCount) return false;
				for (uint8 Index = 0; Index < ArgCount; ++Index)
				{
					const nx::type& Declared = Params[Index].t;
					if (Args[Index].kind != Declared.kind && !(Declared.optional && Args[Index].kind == nx::type_kind::none)) return false;
				}
			}
			FNodeLangExprValue Value;
			const TConstArrayView<FNodeLangExprValue> ArgView(reinterpret_cast<const FNodeLangExprValue*>(Args), ArgCount);
			if (!Bridge.Context->Callee->Call(Function, ArgView, Bridge.Expr->Strings, Bridge.Context->Refs, Value)) return false;
			// The declared result type (or none, when the declaration says optional), nothing else reaches the VM
			if (Bridge.Functions && Function < Bridge.Functions->size())
			{
				const nx::type& Declared = (*Bridge.Functions)[Function].result;
				const nx::type_kind Kind = static_cast<nx::type_kind>(Value.Type);
				if (Kind != Declared.kind && !(Declared.optional && Kind == nx::type_kind::none)) return false;
			}
			Result = *reinterpret_cast<const nx::value*>(&Value);
			return true;
		}
	};

	const nx::program_view View = MakeView(Expr, Context.ExtraStringCount);

	FCallBridge Bridge{ &Context, &Expr, FunctionCount, static_cast<const std::vector<nx::env_function>*>(Functions) };
	nx::eval_context Ctx;
	Ctx.slots = reinterpret_cast<const nx::value*>(Context.Slots.GetData());
	Ctx.slot_count = static_cast<size_t>(Context.Slots.Num());
	Ctx.call = &FCallBridge::Thunk;
	Ctx.user = &Bridge;
	Ctx.stack = reinterpret_cast<nx::value*>(Context.Stack.GetData());
	Ctx.stack_capacity = static_cast<size_t>(Context.Stack.Num());
	Ctx.env_hash = EnvironmentHash;

	nx::value Result;
	nx::span ErrorSpan;
	const nx::eval_status Status = nx::evaluate(View, Ctx, Result, ErrorSpan);
	if (Status != nx::eval_status::ok)
	{
		OutErrorOffset = static_cast<int32>(ErrorSpan.offset);
		switch (Status)
		{
		case nx::eval_status::div_zero: return ENodeLangEvalStatus::DivZero;
		case nx::eval_status::call_failed: return ENodeLangEvalStatus::CallFailed;
		case nx::eval_status::stack_overflow: return ENodeLangEvalStatus::StackOverflow;
		case nx::eval_status::not_finite: return ENodeLangEvalStatus::NotFinite;
		default: return ENodeLangEvalStatus::BadProgram;
		}
	}
	Out.Type = static_cast<ENodeLangExprType>(Result.kind);
	Out.B = Result.b;
	Out.N = Result.n;
	Out.Id = static_cast<int32>(Result.id);
	return ENodeLangEvalStatus::Ok;
}
