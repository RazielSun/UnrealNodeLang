# Getting started

Four setups, from no code to a program stored in an asset. The plugin is installed as in the
[README](../README.md#install) and the editor target is built. `<Editor>` is the engine's `UnrealEditor-Cmd`
(`UnrealEditor-Cmd.exe` on Windows) and `<Project>` your `.uproject`.

## 1. Check text from the command line

The `NodeLangCheck` commandlet (module `UnrealNodeLangEditor`) parses every `.ng` file under a path and prints each
diagnostic as `file:line: error: message`. It checks syntax and the header, never a dialect's meaning.

```bash
<Editor> <Project> -run=NodeLangCheck -path=Plugins/UnrealNodeLang/Examples -unattended -nullrhi
```

Exit 0: no error. Exit 1: at least one error, each on a `LogNodeLangCheck` line. Exit 2: a missing path. A relative
path is taken from the project folder. In CI this is the cheapest gate for text files. Outside Unreal, the library's
`nodelang check` tool does the same ([library README](../Source/ThirdParty/NodeLangLibrary/README.md)).

## 2. A dialect reader

A dialect is code of yours that walks the parsed document and gives node types and arguments a meaning. Add
`UnrealNodeLangCompiler` to your module's `Build.cs`, then:

```cpp
#include "NodeLangDialect.h"

bool ReadQuest(const FString& Text, const FString& File, TArray<FNodeLangDiagnostic>& Diags)
{
	FNodeLangDocument Doc;
	FNodeLang::Parse(Text, File, Doc, Diags);
	FNodeLangDialect Dialect(FNodeLangHeaderRule(TEXT("quest")), File, Diags);
	Dialect.CheckHeader(Doc);  // `#! nodelang 0.5 quest`; another dialect is an error
	Dialect.Forbid(Doc, ENodeLangConstruct::Blocks | ENodeLangConstruct::Bodies | ENodeLangConstruct::Edges);
	for (const FNodeLangDecl& Decl : Doc.Decls)
	{
		if (Decl.Callee != TEXT("Step")) { Dialect.Error(Decl.CalleeLocation, TEXT("unknown node type")); continue; }
		for (const FNodeLangArg& Arg : Decl.Args)
		{
			// Arg.IsNamed(), Arg.Name, Arg.Value.Text, Arg.Value.Number; Arg.Location for an error on its line
		}
	}
	return !Dialect.HasErrors();
}
```

`FNodeLangDiagnostic::ToString()` gives `file:line: error: message`. The complete reader, which also checks that
`after:` names an earlier step, is the spec
[NodeLangQuickStartSpec.cpp](../Source/UnrealNodeLangTests/Specs/Examples/NodeLangQuickStartSpec.cpp); run it with
`Automation RunTests NodeLang.Examples.QuickStart`. The grammar (blocks, bodies, edges, lists, paths) is in
[GRAMMAR.md](../Source/ThirdParty/NodeLangLibrary/docs/GRAMMAR.md).

An importer usually reads the text in the editor and writes the result into your own assets, so a game never parses.

## 3. NLX: compile a condition, store it, run it

NLX expressions are typed against an environment: the names, enums and functions your code provides. Compile at import
(`UnrealNodeLangCompiler`), store the `FNodeLangExpr` in a `UPROPERTY` of your asset, evaluate at game time
(`UnrealNodeLang` only).

```cpp
#include "NodeLangExpr.h"
#include "NodeLangExprCompiler.h"

FNodeLangEnvironment Env;
const int32 Alarm = Env.AddName(TEXT("alarm"), FNodeLangTypeDesc::Of(ENodeLangExprType::Bool), false);
const int32 Distance = Env.AddName(TEXT("distance"), FNodeLangTypeDesc::Of(ENodeLangExprType::Number), false);

// Import time.
FNodeLangExpr Expr;  // a UPROPERTY() in your asset
TArray<FNodeLangExprDiagnostic> Errors;
if (!NodeLangCompileExpr(TEXT("alarm and distance < 500"), Env, Expr, Errors)) { /* report Errors */ }

// Game time: one value per declared name, in slot order; a stack of Expr.MaxStack values.
TArray<FNodeLangExprValue> Slots;
Slots.SetNum(2);
Slots[Alarm].Type = ENodeLangExprType::Bool;     Slots[Alarm].B = true;
Slots[Distance].Type = ENodeLangExprType::Number; Slots[Distance].N = 320;
TArray<FNodeLangExprValue> Stack;
Stack.SetNum(Expr.MaxStack);

FNodeLangEvalContext Context;
Context.Slots = Slots;
Context.Stack = Stack;
FNodeLangExprValue Result;
int32 ErrorOffset = INDEX_NONE;
const bool bOk = NodeLangEvaluate(Expr, Env, Context, Result, ErrorOffset) == ENodeLangEvalStatus::Ok;
// bOk && Result.B == true
```

The program records the environment's hash: evaluated with a different environment it returns `BadProgram` instead of
reading the wrong slots, and the asset should be reimported. Functions are declared with `AddFunction` and called
through an `INodeLangExprCallee` in the context. The source text is editor data and is not cooked. The language, its
types and the bytecode are in [NLX.md](../Source/ThirdParty/NodeLangLibrary/docs/NLX.md).

## 4. Watch a folder in the editor

`FNodeLangSourceWatcher` (module `UnrealNodeLangEditor`) watches folders and broadcasts once the files have been quiet
for a moment; `ReportDiagnostics` writes the errors to the **NodeLang** page of the Message Log.

```cpp
#include "NodeLangSourceWatcher.h"

TUniquePtr<FNodeLangSourceWatcher> Watcher = MakeUnique<FNodeLangSourceWatcher>(TArray<FString>{ TEXT(".quest.ng") });
Watcher->OnSourcesChanged().AddLambda([](const TArray<FString>& Paths)
{
	FNodeLangSourceWatcher::ReportDiagnostics(Paths);
	// reimport your assets from Paths
});
Watcher->WatchDirectory(FPaths::ProjectContentDir() / TEXT("Quests"));
```

Keep the watcher in an editor module and call `Shutdown()` before the module unloads.

## 5. VS Code

`Source/ThirdParty/NodeLangLibrary/editors/vscode/install.sh` (Linux, macOS) or `install.ps1` (Windows) builds the
`nodelang` tool and installs the extension: highlighting, diagnostics, formatting, outline, go to definition, rename
and a read-only graph view. Its [README](../Source/ThirdParty/NodeLangLibrary/editors/vscode/README.md) explains how a
dialect adds its own checks and node schemas.
