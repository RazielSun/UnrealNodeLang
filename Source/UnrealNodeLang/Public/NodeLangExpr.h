// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "NodeLangVersion.h"

#include "NodeLangExpr.generated.h"

// NLX, the typed expression language (NLX.md): the runtime half. A consumer builds an FNodeLangEnvironment, gets
// FNodeLangExpr programs from the UnrealNodeLangCompiler module (NodeLangExprCompiler.h) at import time, stores them in assets
// and evaluates them here with caller-owned slots and stack. Nothing in this module parses, and evaluation allocates
// nothing. A game that only runs imported programs needs this module alone.

/** Same order as the library's nlx::type_kind. */
UENUM()
enum class ENodeLangExprType : uint8
{
	Bool,
	Number,
	String,
	Name,
	Enum,
	Ref,
	None,
	List,
};

/** A value on the VM stack or in a slot. Id is type-relative: String/Name index FNodeLangExpr::Strings (an index outside
 *  the table is foreign text and equals nothing), Enum carries the declaration ordinal, Ref indexes the caller-owned weak
 *  Refs table. The layout matches the library's nlx::value so evaluation can view reflected arrays without copying. */
USTRUCT()
struct UNREALNODELANG_API FNodeLangExprValue
{
	GENERATED_BODY()

	UPROPERTY()
	ENodeLangExprType Type = ENodeLangExprType::None;

	UPROPERTY()
	bool B = false;

	UPROPERTY()
	double N = 0;

	UPROPERTY()
	int32 Id = INDEX_NONE;
};

/** One bytecode op; the layout matches the library's nlx::op. A and B are opcode-specific (NLX.md). */
USTRUCT()
struct UNREALNODELANG_API FNodeLangExprOp
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 Code = 0;

	UPROPERTY()
	uint16 A = 0;

	UPROPERTY()
	uint32 B = 0;

	/** UTF-8 byte offset and length inside FNodeLangExpr::Source. Not cooked (they point into Source). */
	UPROPERTY()
	int32 SpanOffset = 0;

	UPROPERTY()
	int32 SpanLength = 0;
};

/**
 * A compiled expression: versioned flat bytecode bound to one environment hash.
 *
 * Serialization: a compact binary form with its own custom version (FNodeLangCustomVersion) instead of tagged
 * properties; Source and op spans are left out of cooked data. Assets saved before API 2.0 (tagged properties) still load.
 * A program whose bytecode version this build does not run is reported once on load and evaluates to BadProgram.
 * A corrupt compact form (a count or MaxStack out of range, a truncated archive) sets the archive error and leaves the
 * expression empty (default-constructed: not IsSet, not IsValid), never half-read.
 */
USTRUCT()
struct UNREALNODELANG_API FNodeLangExpr
{
	GENERATED_BODY()

	UPROPERTY()
	int32 BytecodeVersion = 0;

	UPROPERTY()
	uint64 EnvironmentHash = 0;

	UPROPERTY()
	ENodeLangExprType ResultType = ENodeLangExprType::None;

	UPROPERTY()
	bool bResultOptional = false;

	UPROPERTY()
	TArray<FNodeLangExprOp> Ops;

	UPROPERTY()
	TArray<FNodeLangExprValue> Constants;

	UPROPERTY()
	TArray<FString> Strings;

	/** The expression text. Editor data: empty in a cooked game. Use IsSet(), not Source, to ask whether there is a program. */
	UPROPERTY()
	FString Source;

	UPROPERTY()
	int32 MaxStack = 0;

	/** Source was not empty when this expression was saved (kept where Source itself is not: cooked data). */
	bool bHadSource = false;

	/** Known bytecode version and at least one op. */
	bool IsValid() const;
	/** Valid and compiled against this environment hash. */
	bool IsCompatible(uint64 EnvHash) const;
	/** True when the expression was written (compiled or not): holds ops or source text. API 2.3: the same in a
	 *  cooked game, where Source is stripped: the compact form keeps a "had source" bit. */
	bool IsSet() const { return Ops.Num() > 0 || !Source.IsEmpty() || bHadSource; }

	bool Serialize(FArchive& Ar);
	void PostSerialize(const FArchive& Ar);
};

template <>
struct TStructOpsTypeTraits<FNodeLangExpr> : public TStructOpsTypeTraitsBase2<FNodeLangExpr>
{
	enum
	{
		WithSerializer = true,
		WithPostSerialize = true,
	};
};

/** Custom version of FNodeLangExpr's binary form. */
struct UNREALNODELANG_API FNodeLangCustomVersion
{
	enum Type
	{
		/** Tagged properties (assets saved before API 2.0). */
		TaggedProperties = 0,
		/** Compact binary form: flags, header, ops, typed constants, strings; source and spans only in editor data. */
		CompactExpr = 1,

		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	static const FGuid GUID;
};

/** A type in an environment declaration. */
struct UNREALNODELANG_API FNodeLangTypeDesc
{
	ENodeLangExprType Type = ENodeLangExprType::None;
	int32 EnumId = INDEX_NONE;                         // Type == Enum (or Element == Enum): FNodeLangEnvironment::AddEnum result
	ENodeLangExprType Element = ENodeLangExprType::None;  // Type == List
	bool bOptional = false;                            // may be none

	static FNodeLangTypeDesc Of(ENodeLangExprType InType, bool bInOptional = false)
	{
		FNodeLangTypeDesc D; D.Type = InType; D.bOptional = bInOptional; return D;
	}
	static FNodeLangTypeDesc OfEnum(int32 InEnumId, bool bInOptional = false)
	{
		FNodeLangTypeDesc D; D.Type = ENodeLangExprType::Enum; D.EnumId = InEnumId; D.bOptional = bInOptional; return D;
	}
};

/** A function parameter. A literal-string parameter accepts only a string literal (never a dynamic expression); a non-empty
 *  RequiredString additionally pins that literal, which selects between overloads. NodeLang attaches no meaning to either. */
struct UNREALNODELANG_API FNodeLangFunctionParam
{
	FNodeLangTypeDesc Type;
	bool bLiteralString = false;
	FString RequiredString;
};

/** Plain environment builder; owns a pimpl to the library's environment. Declaration order is identity: names, enums and
 *  functions keep the order they are added in, and the hash covers that order. A consumer that fills it from an unordered
 *  map must sort into an explicit order first. Lives in the runtime module: a game rebuilds it to check asset hashes.
 *
 *  Validation (API 2.1): a declaration that cannot be represented is rejected. The Add* call returns INDEX_NONE, adds
 *  nothing and appends a message to GetErrors():
 *  - a duplicate name, enum or enum value (FName comparison, case-insensitive like the hash);
 *  - an enum type whose EnumId is not an AddEnum result (INDEX_NONE never silently means enum 0) - also an ensure;
 *  - more than 65536 names, enums or functions (slots and ids are 16-bit), or more than 255 parameters - also an ensure.
 *  An overload with exactly the parameters of an earlier one of the same name is kept, so ids stay stable, and listed in
 *  GetErrors(): every call it matches is ambiguous (NLX0013).
 *
 *  Names (API 2.2): expressions find names, enum values and functions ignoring ASCII case, the way FName identity
 *  works. A cooked game (no case-preserving FName) may return another spelling of a declared name than the editor did
 *  (`speed` for `Speed`), so case-sensitive lookup would reject text that compiled in the editor. Declarations that
 *  differ only in case are duplicates (rejected above; function spellings form one overload set). The option is part of
 *  neither GetHash() nor the bytecode. SetCaseInsensitiveNames(false) restores the library's exact matching. */
class UNREALNODELANG_API FNodeLangEnvironment
{
public:
	FNodeLangEnvironment();
	~FNodeLangEnvironment();
	FNodeLangEnvironment(const FNodeLangEnvironment&) = delete;
	FNodeLangEnvironment& operator=(const FNodeLangEnvironment&) = delete;
	/** Moves the declarations (a builder function can return an environment); the moved-from one is empty and usable. */
	FNodeLangEnvironment(FNodeLangEnvironment&& Other);
	FNodeLangEnvironment& operator=(FNodeLangEnvironment&& Other);

	/** Declares a name (spelled exactly as written in expressions, including a leading `$`); returns its slot, or INDEX_NONE. */
	int32 AddName(FName Name, FNodeLangTypeDesc Type, bool bOptional);
	/** Declares an enum with ordered values; returns the id for FNodeLangTypeDesc::OfEnum, or INDEX_NONE. */
	int32 AddEnum(FName Name, TArrayView<const FName> Values);
	/** Declares an unconstrained function; returns its id (the value passed to INodeLangExprCallee::Call), or INDEX_NONE. */
	int32 AddFunction(FName Name, TArrayView<const FNodeLangTypeDesc> Params, FNodeLangTypeDesc Result);
	/** Declares one overload with literal-string constraints; returns its id, or INDEX_NONE. */
	int32 AddFunctionOverload(FName Name, TArrayView<const FNodeLangFunctionParam> Params, FNodeLangTypeDesc Result);
	void SetDollarNames(bool bEnabled);
	void SetWordCompareAliases(bool bEnabled);
	/** API 2.2: on by default (see the class comment). Changes lookup only, not GetHash(). */
	void SetCaseInsensitiveNames(bool bEnabled);
	bool IsCaseInsensitiveNames() const;
	/** API 2.2: number of declared functions; a valid program never calls an id at or beyond it. */
	int32 NumFunctions() const;

	/** Problems found while declaring, in order (see the class comment). Empty for a well-formed environment. */
	TConstArrayView<FString> GetErrors() const;
	bool HasErrors() const { return GetErrors().Num() > 0; }
	/** API 2.3: declarations that are kept but that NLX text cannot write, e.g. a kebab-case name `is-falling`
	 *  (NLX reads `is - falling`). Not errors: the slot order and the hash stay as declared. */
	TConstArrayView<FString> GetWarnings() const;

	/**
	 * Identity stored in compiled programs and compared at runtime: FNV-1a 64 over the canonical serialization with ASCII
	 * letters folded to lower case. Names arrive as FNames, whose spelling a cooked game does not preserve. Computed once
	 * and cached until the next Add* / Set* call, so it is cheap on hot paths and allocation-free after the first call.
	 */
	uint64 GetHash() const;
	/** The library's case-sensitive hash of the same canonical text (NLX.md), as the CLI and goldens print it. */
	uint64 GetLibraryHash() const;
	FString GetCanonical() const;

private:
	friend struct FNodeLangEnvironmentAccess;
	TUniquePtr<struct FNodeLangEnvironmentImpl> Impl;
};

/** UnrealNodeLangCompiler's way to the library environment inside FNodeLangEnvironment (an opaque pointer to
 *  nlx::environment in the NODELANG_NAMESPACE both modules compile with). Not for consumers. */
struct UNREALNODELANG_API FNodeLangEnvironmentAccess
{
	static const void* GetLibraryEnvironment(const FNodeLangEnvironment& Env);
};

/** Host side of function calls. Both tables are read-only: the callee never casts integers to pointers or retains actors.
 *  An invalid ref index resolves to null; the consumer's neutral-value rule decides what that means. */
class UNREALNODELANG_API INodeLangExprCallee
{
public:
	virtual ~INodeLangExprCallee() = default;
	virtual bool Call(int32 FunctionId, TConstArrayView<FNodeLangExprValue> Args, TConstArrayView<FString> ProgramStrings,
		TConstArrayView<TWeakObjectPtr<UObject>> Refs, FNodeLangExprValue& Out) = 0;
};

enum class ENodeLangEvalStatus : uint8
{
	Ok,
	DivZero,
	CallFailed,
	StackOverflow,
	BadProgram,  // unknown bytecode version, environment mismatch or a malformed program: never executed
	NotFinite,
};

/**
 * Everything evaluation touches is caller-owned.
 *
 * EnvironmentHash is the GetHash() of the environment the host evaluates with NOW: the one whose slot order fills
 * Slots and whose function ids Callee dispatches. Evaluation runs only when it equals the program's own
 * FNodeLangExpr::EnvironmentHash, so a program compiled against an older environment is BadProgram instead of reading the
 * wrong slots or calling the wrong functions. Never copy FNodeLangExpr::EnvironmentHash into it: that makes the check
 * compare the program with itself. Prefer the NodeLangEvaluate overload that takes the environment, which fills it.
 */
struct FNodeLangEvalContext
{
	TConstArrayView<FNodeLangExprValue> Slots;
	TConstArrayView<TWeakObjectPtr<UObject>> Refs;
	INodeLangExprCallee* Callee = nullptr;
	TArrayView<FNodeLangExprValue> Stack;  // at least FNodeLangExpr::MaxStack entries
	/** The current environment's GetHash() (see above). Ignored by the overload that takes the environment. */
	uint64 EnvironmentHash = 0;
	/**
	 * API 1.1: string/name ids the caller interned for this evaluation, after the program's own table. A slot or
	 * call result whose text is not among FNodeLangExpr::Strings may carry id Strings.Num() + k, where k indexes the
	 * caller's per-evaluation table (equal texts must get equal ids). Ids at or beyond Strings.Num() + ExtraStringCount
	 * stay foreign text that equals nothing.
	 */
	int32 ExtraStringCount = 0;
};

/** API 2.3: evaluation without the environment: no check of function ids or function result types against the
 *  declarations, and Context.EnvironmentHash is trusted as given. For tests, tools and hosts that do the checks
 *  themselves; game code uses the overload that takes the environment. Stateless and allocation-free. OutErrorOffset is
 *  the failing op's span offset (INDEX_NONE on success; 0 in a cooked game, where spans are not stored). The result's
 *  type is still checked against Expr.ResultType: a program whose value has another type is BadProgram. */
UNREALNODELANG_API ENodeLangEvalStatus NodeLangEvaluateUnchecked(const FNodeLangExpr& Expr, const FNodeLangEvalContext& Context, FNodeLangExprValue& Out, int32& OutErrorOffset);

/** Before API 2.3: the same as NodeLangEvaluateUnchecked. The caller-chosen hash and the missing function checks made it
 *  the root of R10; deprecated in API 2.3. */
UE_DEPRECATED(5.8, "NodeLang API 2.3: use NodeLangEvaluate(Expr, Environment, Context, Out, Offset), or NodeLangEvaluateUnchecked in tests and tools.")
UNREALNODELANG_API ENodeLangEvalStatus NodeLangEvaluate(const FNodeLangExpr& Expr, const FNodeLangEvalContext& Context, FNodeLangExprValue& Out, int32& OutErrorOffset);

/** API 2.2: the enforceable form. Uses Environment.GetHash() (cached, allocation-free) whatever
 *  Context.EnvironmentHash says, and a call to a function id the environment does not declare fails (CallFailed) before it
 *  reaches the callee. API 2.3: a function whose value has another type than its declared result (or none for
 *  an optional result) fails the same way (CallFailed), and the program's value must have Expr.ResultType (BadProgram). */
UNREALNODELANG_API ENodeLangEvalStatus NodeLangEvaluate(const FNodeLangExpr& Expr, const FNodeLangEnvironment& Environment, const FNodeLangEvalContext& Context,
	FNodeLangExprValue& Out, int32& OutErrorOffset);

/** Bytecode version this build runs (programs with another version are BadProgram). */
UNREALNODELANG_API int32 NodeLangBytecodeVersion();
