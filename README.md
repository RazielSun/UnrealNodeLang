# UnrealNodeLang

<p>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="License: MIT"></a>
  <img src="https://img.shields.io/badge/Unreal_Engine-5.8_%7C_5.9-313131.svg" alt="Unreal Engine 5.8 and 5.9">
  <img src="https://img.shields.io/badge/tested_on-Linux-lightgrey.svg" alt="Tested on Linux">
  <img src="https://img.shields.io/badge/version-0.8.0_beta-orange.svg" alt="Version 0.8.0 beta">
</p>

Node graphs as plain text, for Unreal Engine C++ projects. You write a graph (a quest, a dialogue, an animation state
machine, a level script) in a small text format, NodeLang; the plugin parses it into Unreal structs with `file:line`
diagnostics, and compiles the expressions in it (NLX) into small programs that a VM runs at game time.

**Status:** beta, version 0.8.0, for Unreal Engine 5.8 and 5.9 (built and tested on Linux for this release; Win64 and
Mac were not built; see [What was run](#what-was-run)). The C++ API may change between minor versions; breaking changes
are marked in [CHANGELOG.md](CHANGELOG.md). License: [MIT](LICENSE). Called **NodeLang** before 0.8.0: see
[Renamed from NodeLang](#renamed-from-nodelang).

<p align="center"><img src="Source/ThirdParty/NodeLangLibrary/docs/images/graph.png" alt="A NodeLang file open in VS Code on the left, and the graph view of the same file on the right: nodes with their arguments, wired by the references between them" width="100%"></p>

## Why

Graph data in Unreal usually lives in Blueprint-style graphs or in custom asset editors. Both are binary assets:
they do not diff, do not merge, cannot be reviewed in a pull request, and a tool or a language model cannot write them.
Data tables are text-friendly, but a graph squeezed into rows loses its wires.

UnrealNodeLang is for C++ teams that want such data as text files next to the code:

- **Diffable, mergeable, reviewable.** One node per line, `name = Type(args)`, references by name. Two people can edit
  the same quest and merge it like code.
- **Errors with a line number.** The parser reports `door.quest.ng:7: error: ...` at import time, in the editor's
  Message Log, from a commandlet in CI, or from the `nodelang` command-line tool, never as a broken asset at runtime.
- **You give the text its meaning.** The plugin knows syntax only. Your *dialect* (a reader of about fifty lines, see
  the quick start) says which node types exist and what their arguments mean; the plugin brings the header check, the
  line map and the diagnostics.
- **Expressions without a scripting runtime.** NLX conditions such as `alarm and distance < 500` are type-checked against
  an environment you declare, compiled at import, stored in assets (`FNodeLangExpr`) and evaluated by a small VM that
  allocates nothing. The source text is not cooked.
- **The same text outside Unreal.** The parser is the [nodelang](#the-nodelang-library-and-the-vs-code-extension)
  library, std-only C++17. Its command-line tool and VS Code extension (highlighting, formatting, navigation, a graph
  view) work on the same files without the editor running.

It is **not for** projects that want designers to build logic visually without touching text: Blueprints and the
engine's graph editors do that better. It is not a scripting language: there are no loops, functions or variables you
can write, only expressions over values your code provides. It ships no game feature (no quest or dialogue system):
you write the dialect. What else it does not do is under [Limitations](#limitations).

## Compared with what you may use today

| | Blueprint / custom graph assets | Data tables, data assets | Python, Angelscript, Lua | Yarn, Ink and similar dialogue tools | UnrealNodeLang |
|---|---|---|---|---|---|
| Stored as | binary `.uasset` | `.uasset`, CSV/JSON import | text scripts | text | text `.ng`, imported into your assets |
| Diff and merge | no (Diff tool for Blueprints only) | rows, as CSV | yes | yes | yes |
| Graph shape (nodes and wires) | yes, visual | no, rows | in code | dialogue flow only | yes, by name, with a graph view in VS Code |
| Who edits | designers, visually | designers, in tables | programmers | writers | programmers and technical designers, in a text editor |
| Meaning of the data | the graph's own nodes | your structs | the language | the tool's model of dialogue | your dialect (C++) |
| Expressions | Blueprint nodes | none | the full language | the tool's own | NLX: typed, compiled at import, no allocation at runtime |
| Errors | Blueprint compile | at import, per row | at runtime or compile | the tool's compiler | at import, `file:line`, also in CI and VS Code |
| Runs outside the editor | no | CSV only | the interpreter | the tool | the `nodelang` CLI and the library |
| Status | part of the engine | part of the engine | engine plugin (Python, editor only) or engine fork | mature, separate runtimes | one author, beta |

**Where the others are better.** Blueprints and custom graph editors are visual, discoverable and need no
programmer; most designers prefer them, and UnrealNodeLang has no visual editor inside Unreal (the graph view is
read-only and lives in VS Code). Data tables are the simplest thing for flat data and every Unreal user knows them.
A scripting language such as Angelscript or Lua is far more powerful: real control flow, functions, hot reload of
logic, and with Angelscript a large community; NLX is deliberately only expressions. Yarn Spinner and Ink are made
for writers, with mature tooling, localisation pipelines and years of shipped games; for branching dialogue alone they
are the better choice. UnrealNodeLang fits when you want *your own* graph format, checked like code, without writing a
parser.

## Install

1. A C++ project (a Blueprint-only project gets a C++ class from **Tools > New C++ Class** first).
2. Put the plugin in `<Project>/Plugins/UnrealNodeLang`:

   ```bash
   git clone https://github.com/RazielSun/UnrealNodeLang Plugins/UnrealNodeLang
   ```

   or unpack a release there. Copy or clone it; do not symlink it, since UnrealBuildTool can fail on a plugin reached
   through a link. A plugin kept outside the project is listed in the `.uproject`'s `AdditionalPluginDirectories`.
3. Enable it in the `.uproject` (or **Edit > Plugins > Programming > UnrealNodeLang**):

   ```json
   "Plugins": [ { "Name": "UnrealNodeLang", "Enabled": true } ]
   ```

4. Add the module you use to your module's `Build.cs`:

   ```csharp
   PublicDependencyModuleNames.AddRange(new string[] { "UnrealNodeLangCompiler" });  // parse text, compile NLX
   // or only "UnrealNodeLang": store and run compiled NLX programs (FNodeLangExpr), no parser
   ```

5. Build the editor target. The plugin needs no other plugin; its modules depend on engine modules only. The test
   module and `CQTest` are for editor targets only.

| Module | Type | Contents |
|---|---|---|
| `UnrealNodeLang` | Runtime | `NodeLangExpr.h`: `FNodeLangExpr` programs (reflected, versioned compact serialization, source not cooked), `FNodeLangEnvironment` and its hash, the VM `NodeLangEvaluate`; `NodeLangVersion.h` |
| `UnrealNodeLangCompiler` | Runtime | `NodeLang.h`, `NodeLangDocument.h`: parser, diagnostics, line map, `FNodeLangWriter`; `NodeLangDialect.h`: header rule and dialect helpers; `NodeLangExprCompiler.h`: `NodeLangCompileExpr`, `NodeLangParseExprTree`, `NodeLangFormatExpr` |
| `UnrealNodeLangEditor` | Editor | the `NodeLangCheck` commandlet, `FNodeLangSourceWatcher` (a debounced folder watcher that reports to the **NodeLang** Message Log) |
| `UnrealNodeLangTests` | Editor | the automation specs (`NodeLang.*`), editor targets only |

A game that only runs imported programs needs `UnrealNodeLang` alone. `UnrealNodeLangCompiler` is a Runtime module so a
dialect may also parse text in a game. The code is platform-neutral (engine modules and std-only C++17); the descriptor
lists no platforms.

## Quick start

With the plugin installed and the editor built (`<Project>` is your `.uproject`, `<Editor>` the engine's
`UnrealEditor-Cmd`, or `UnrealEditor-Cmd.exe` on Windows):

1. Check the example file, a three-step quest ([Examples/door.quest.ng](Examples/door.quest.ng)):

   ```
   #! nodelang 0.5 quest
   note = Step("Read the note")
   key = Step("Find the key", after: note)
   door = Step("Open the door", after: key, reward: 50)
   ```

   ```bash
   <Editor> <Project> -run=NodeLangCheck -path=Plugins/UnrealNodeLang/Examples -unattended -nullrhi
   ```

   It exits 0 and prints no diagnostic.
2. Break it: copy the file to `Saved/bad.quest.ng`, delete the `)` at the end of the `key` line, and run the same
   command with `-path=Saved/bad.quest.ng`. It exits 1 and prints a `LogNodeLangCheck` line with the file, the line of
   the `key` node in the example (6) and the message: `.../Saved/bad.quest.ng:6: error: missing ')'`.
3. Give the text a meaning: a dialect is a reader in your module. With `UnrealNodeLangCompiler` in your `Build.cs`:

   ```cpp
   #include "NodeLangDialect.h"

   FNodeLangDocument Doc;
   TArray<FNodeLangDiagnostic> Diags;
   FNodeLang::Parse(Text, File, Doc, Diags);

   FNodeLangDialect Dialect(FNodeLangHeaderRule(TEXT("quest")), File, Diags);
   Dialect.CheckHeader(Doc);
   for (const FNodeLangDecl& Decl : Doc.Decls)
   {
   	if (Decl.Callee != TEXT("Step")) Dialect.Error(Decl.CalleeLocation, TEXT("unknown node type"));
   	// Decl.Name, Decl.Args[i].Name, Decl.Args[i].Value ...
   }
   for (const FNodeLangDiagnostic& Diag : Diags) UE_LOG(LogTemp, Error, TEXT("%s"), *Diag.ToString());  // file:line: error: ...
   ```

   The whole reader, with arguments and references checked, is
   [NodeLangQuickStartSpec.cpp](Source/UnrealNodeLangTests/Specs/Examples/NodeLangQuickStartSpec.cpp).
4. Run that reader on the example as a test:

   ```bash
   <Editor> <Project> -unattended -nullrhi -ExecCmds="Automation RunTests NodeLang.Examples.QuickStart;Quit"
   ```

   Two tests pass: the file reads as three steps, and a wrong reference is reported on its line.

Next: compiling NLX conditions, storing them in an asset, watching a folder and the VS Code extension are in
[docs/getting-started.md](docs/getting-started.md).

## Documentation

Read these in this order:

| Document | For |
|---|---|
| [docs/getting-started.md](docs/getting-started.md) | The quick start in more detail, a dialect reader, NLX in an asset, the folder watcher, VS Code |
| [Examples/door.quest.ng](Examples/door.quest.ng) | The example file the quick start and its spec use |
| [Grammar](Source/ThirdParty/NodeLangLibrary/docs/GRAMMAR.md) | The text format, version 0.5 |
| [NLX](Source/ThirdParty/NodeLangLibrary/docs/NLX.md) | The expression language: types, environments, bytecode |
| [CHANGELOG.md](CHANGELOG.md) | What changed per version; breaking changes are marked |
| [CONTRIBUTING.md](CONTRIBUTING.md), [AGENTS.md](AGENTS.md) | Working on the plugin: rules, checks |

**Coding agents** in a project that uses the plugin: add a line to the project's own `AGENTS.md` / `CLAUDE.md` such as
"`.ng` files are NodeLang text read by the UnrealNodeLang plugin; read `Plugins/UnrealNodeLang/docs/getting-started.md`
and the grammar in `Plugins/UnrealNodeLang/Source/ThirdParty/NodeLangLibrary/docs/GRAMMAR.md` before editing them; the
dialect reader in our code defines what nodes mean". The plugin's own `AGENTS.md` is for working on the plugin itself.

## The nodelang library and the VS Code extension

The parser, the NLX compiler and VM, the `nodelang` command-line tool and the VS Code extension are the
[nodelang](https://github.com/RazielSun/nodelang) library, a std-only C++17 project that has nothing to do with Unreal.
This plugin carries a **copy** of it in [Source/ThirdParty/NodeLangLibrary](Source/ThirdParty/NodeLangLibrary/README.md)
(nodelang 0.6.0) and wraps it in Unreal types; the only file of the plugin in that folder is
`NodeLangLibrary.Build.cs`. A copy and not a git submodule, so a plain clone or a downloaded ZIP builds with nothing
else to fetch. Changes to the parser, NLX, the CLI or the extension go to the library's repository and arrive here with
its next version.

The VS Code extension (`razielsun.nodelang-vscode`) gives highlighting, diagnostics, formatting, outline, go to
definition, rename and the graph view shown above. Install it from source with
`Source/ThirdParty/NodeLangLibrary/editors/vscode/install.sh` (or `install.ps1`); see its
[README](Source/ThirdParty/NodeLangLibrary/editors/vscode/README.md). Dialects add their own checks to it through its
API.

## Versions

Eight numbers, each guarding something else. Bumping one never implies another.

| Number | Where | Now | Breaks when it changes | Checked by |
|---|---|---|---|---|
| Plugin `VersionName` | `UnrealNodeLang.uplugin` | 0.8.0 | nothing by itself (release label) | people |
| Library | `nodelang/version.hpp` in the library | 0.6.0 | users of the library outside Unreal | `find_package(nodelang 0.6)` |
| API `MAJOR.MINOR` | `NodeLangVersion.h` (`NODELANG_API_VERSION_*`) | 2.4 | MAJOR: consumer **sources**; MINOR only adds | `NODELANG_REQUIRE_API(M, m)` in consumers (compile time), `FNodeLang::GetApiVersion()` (binary packages) |
| Grammar `M.m` | first line `#! nodelang 0.5 ...`; `NODELANG_GRAMMAR_VERSION_*` | 0.5 (reads 0.4) | **text**: a newer file is rejected by older parsers (NL0001) | `FNodeLang::Parse`, `FNodeLangHeaderRule::MinGrammar*` |
| Dialect version `N` | `#! nodelang 0.5 <dialect> N` (optional, default 1) | per dialect | the dialect's meaning of the text | `FNodeLangHeaderRule` Min/MaxDialectVersion |
| Bytecode | `nlx::bytecode_version`, `NodeLangBytecodeVersion()` | 1 | compiled **assets** (programs evaluate to BadProgram; reimport) | `FNodeLangExpr::IsValid`, load warning |
| `FNodeLangCustomVersion` | `NodeLangExpr.cpp` | 1 (CompactExpr) | the binary form of `FNodeLangExpr` (older forms keep loading) | the archive |
| Environment schema | `nlx::environment::schema_version` (`nlx-env` JSON) | 1 | environment JSON files and the hash | `GetHash()` stored in programs |

While the plugin is 0.x, a minor version may break the C++ API or module names (marked in the changelog); a patch
version does not.

## Renamed from NodeLang

Before 0.8.0 the plugin was `NodeLang` with modules `NodeLang`, `NodeLangCompiler`, `NodeLangEditor` and
`NodeLangTests`. To update a project:

- in the `.uproject` and in any plugin that depends on it, `"Name": "NodeLang"` becomes `"Name": "UnrealNodeLang"`;
- in `Build.cs`, `"NodeLang"` becomes `"UnrealNodeLang"` and `"NodeLangCompiler"` becomes `"UnrealNodeLangCompiler"`
  (likewise `NodeLangEditor`);
- the folder becomes `Plugins/UnrealNodeLang`; delete the old one, with its `Binaries` and `Intermediate`.

C++ code does not change: headers, types (`FNodeLang*`), functions, log categories and macros other than the module
export macros keep their names. Assets saved with the old plugin refer to `/Script/NodeLang`; the plugin's
`Config/DefaultUnrealNodeLang.ini` redirects each old package to the new one, so they load without a resave (a resave
writes the new name).

## Limitations

- No visual editor in Unreal; the graph view in VS Code is read-only.
- No game feature: the dialect, the importer that turns text into your assets and the meaning of every node are yours.
- NLX is expressions only: no statements, loops or user functions; functions come from the environment your code
  declares.
- Win64 and Mac were not built for 0.8.0 (see below); the code has no platform-specific part.
- One sample file, no sample content or map.

## What was run

Unreal Engine 5.8 and 5.9 only; earlier engines are not checked.

| Engine, platform | Version, date | What ran |
|---|---|---|
| 5.9.0 and 5.8.4, Linux (bundled clang) | 0.8.0, 2026-12-29 | `python3 Tools/check_plugin.py --engine <root>` from this repository: editor, Development and Shipping game builds of a project holding only this plugin, and every `NodeLang.` spec: 50 of 50 passed on each engine. On 5.9.0 also the quick start and the getting-started C++ in that project, and `RunUAT BuildPlugin -StrictIncludes` for Linux (editor, Development and Shipping game) ([proof](docs/proofs/2026-12-29-linux-quick-start/README.md)) |
| Win64, Mac | | not built for 0.8.0 |

## Checks

| Command | What it checks | Needs |
|---|---|---|
| `python3 Tools/check_plugin.py --engine <engine root>` | the plugin alone in a new project: editor, Development and Shipping builds, then the `NodeLang.` tests | Unreal Engine |
| `Tools/nl_lib_test.sh`, `Tools/nl_lib_test.ps1` | the library copy: its CTest suite (Windows: more compiler modes) | GCC and Clang, or Visual Studio; CMake |
| `Source/ThirdParty/NodeLangLibrary/editors/vscode/run_tests.sh` | the VS Code extension, without VS Code | Node.js, CMake |

The tests keep the name of the text format (`NodeLang.*`), not of the plugin.

## License

MIT, see [LICENSE](LICENSE). The VS Code extension ships elkjs (EPL-2.0) unmodified:
[THIRD_PARTY_NOTICES.md](Source/ThirdParty/NodeLangLibrary/editors/vscode/THIRD_PARTY_NOTICES.md). The library copy
carries its own [LICENSE](Source/ThirdParty/NodeLangLibrary/LICENSE) (MIT, same author). Issues and pull requests:
[CONTRIBUTING.md](CONTRIBUTING.md).
