# Changelog

## 0.8.0 — 2026-12-29

The first public release, in its own repository (github.com/RazielSun/UnrealNodeLang). Unreal Engine 5.8 and 5.9.

- **Breaking: the plugin is called UnrealNodeLang.** The descriptor is `UnrealNodeLang.uplugin` and the modules are
  `UnrealNodeLang`, `UnrealNodeLangCompiler`, `UnrealNodeLangEditor` and `UnrealNodeLangTests` (were `NodeLang*`); their
  export macros are `UNREALNODELANG_API`, `UNREALNODELANGCOMPILER_API` and `UNREALNODELANGEDITOR_API`. Update the
  plugin name in the `.uproject` and in dependent plugins, the module names in `Build.cs`, and the folder
  (`Plugins/UnrealNodeLang`). C++ types, headers, functions, log categories, the `NodeLangCheck` commandlet, the
  **NodeLang** Message Log page and the test names (`NodeLang.*`) are unchanged, and so is the wrapper API (2.4).
- **Old assets load unchanged.** `Config/DefaultUnrealNodeLang.ini` ships `PackageRedirects` from each
  `/Script/NodeLang*` package to its `/Script/UnrealNodeLang*` name, so an `FNodeLangExpr` saved with the old plugin
  is found without a resave; a resave writes the new name.
- Documentation for users: a README with why, who it is not for, a comparison, install and a quick start that was run
  in a clean project; `docs/getting-started.md`; issue forms, a pull-request template and CI for the checks that need
  no engine; `Resources/Icon128.png`.
- `Tools/check_plugin.py` runs the `NodeLang.` tests by default.
- `RunUAT BuildPlugin -StrictIncludes` builds: `NodeLangDialect.cpp` includes `UObject/TextProperty.h` itself. A packaged
  plugin now carries `Config/DefaultUnrealNodeLang.ini` (the redirects), `docs/` and `Resources/`.
- Carries nodelang 0.6.0.

## 0.7.0 — not published

Prepared as the first public release under the name NodeLang; it shipped as 0.8.0 instead.

- **MIT licence.** `LICENSE` added, and every source file names it.
- **The library stands alone.** `Source/ThirdParty/NodeLangLibrary` (nodelang 0.6.0) is a complete CMake project with its own
  README, documents, example and tests; the grammar and NLX documents moved into it. The plugin's API is unchanged.
- Loading a corrupt program is fast and safe: `verify_structure` is linear in the program's size and rejects lists that
  share constants. A forged asset could hang the load or make one evaluation scan the whole constant table at every op.
- `NodeLangTests` is an Editor module: the tests no longer build into game targets.
- README quick start with a tested example (`Examples/door.quest.ng`); `Tools/check_plugin.py` builds and tests the
  plugin in a project of its own; the VS Code extension's tests need no other plugin.
- The VS Code extension, in the library's `editors/vscode`: highlighting, diagnostics, formatting, outline, go to definition, rename, the
  graph view, and hover and completion from a dialect's schema.
