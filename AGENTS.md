# AGENTS.md — UnrealNodeLang

Rules for a coding agent working inside the UnrealNodeLang plugin (the NodeLang text format for Unreal). Users of the plugin read [docs/getting-started.md](docs/getting-started.md) instead. Links and paths are relative to this plugin.
A host project's own `AGENTS.md` / `CLAUDE.md` rules apply on top of these.

- **The library stays std-only C++17 with no exceptions.** `Source/ThirdParty/NodeLangLibrary/` has no Unreal, allocator,
  C ABI or third-party dependency, and names no engine. The folder is a repository of its own that this plugin carries a copy
  of: it must build, test and read well alone (`NodeLangLibrary.Build.cs` is the plugin's only file in it). Check it with
  `Tools/nl_lib_test.sh` (GCC and Clang).
- **Two modules, one library translation unit each.** `UnrealNodeLang` (runtime: `FNodeLangExpr`, environment, VM) compiles
  `src/nlx_runtime.cpp` in `Source/UnrealNodeLang/Private/NodeLangRuntimeLibrary.cpp`. `UnrealNodeLangCompiler` (document parser, NLX
  compiler) compiles `src/nodelang.cpp` with `NODELANG_SPLIT_RUNTIME` in `Source/UnrealNodeLangCompiler/Private/NodeLangLibrary.cpp`
  and calls the runtime half through `NODELANG_RUNTIME_API`. Nothing else includes library sources. The settings of the
  plugin's copy (namespace, export macro) are in `NodeLangLibrary.Build.cs`.
- **NLX lives in the std-only library** (`include/nodelang/nlx.hpp`; compiler `src/nlx.cpp`, included only by `nodelang.cpp`;
  runtime `src/nlx_runtime.cpp`; shared helpers `src/nlx_common.hpp`); its contract is [NLX.md](Source/ThirdParty/NodeLangLibrary/docs/NLX.md) and
  environments are consumer data, never baked into NodeLang.
- **The public wrapper API exposes only Unreal types.** No `std::` and no `nodelang/` header under any module's `Public/`.
- **`FNodeLangExpr` serialization is versioned** (`FNodeLangCustomVersion`). A change to its binary form adds a version
  and keeps reading the older ones; the tagged-property fallback reads assets saved before API 2.0.
- **Tests** live in `Source/UnrealNodeLangTests/Specs/<Folder>/` and register `NodeLang.<Folder>.*` (the text format's name, kept on purpose).
- **The dialect owns meaning.** NodeLang knows syntax, the optional `#! nodelang <M>.<m> [dialect [N]]` header (grammar version M.m, dialect version N; one check: `FNodeLang::CheckHeader(Doc, FNodeLangHeaderRule, ...)`) and
  line mapping; node types, args and bodies are interpreted by the dialect owner.
- **MIT.** Every source file starts with the copyright line that names [LICENSE](LICENSE).
- Grammar: [GRAMMAR.md](Source/ThirdParty/NodeLangLibrary/docs/GRAMMAR.md).
- **Names.** Plugin and modules are `UnrealNodeLang*` (renamed from `NodeLang*` in 0.8.0); C++ types keep the `FNodeLang`
  prefix, headers keep their names, logs stay `LogNodeLang*`, tests `NodeLang.*`. A renamed or moved reflected type needs a
  redirect in `Config/DefaultUnrealNodeLang.ini`, which ships with the plugin.
