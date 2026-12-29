# 0.8.0 builds alone and passes every test on UE 5.9.0 and 5.8.4; the quick start runs in a clean project

Date: 2026-12-29
Machine: AMD Ryzen 7 8845HS, Linux 7.0, UE 5.9.0 and 5.8.4 (each with its bundled clang toolchain), python3
Commit: the 0.8.0 export in this repository's working tree, before it was committed

## Commands

From the root of this repository, once per engine, one after the other (two UnrealBuildTool runs at once collide on
their shared log file), each with a work folder of its own:

```bash
python3 Tools/check_plugin.py --engine <engine root> --work <work>
```

Strict includes (no unity build, no shared PCH), 5.9.0 only:

```bash
<5.9.0 root>/Engine/Build/BatchFiles/RunUAT.sh BuildPlugin -Plugin=$PWD/UnrealNodeLang.uplugin -Package=<dir> -StrictIncludes -TargetPlatforms=Linux
```

Then the README quick start, literally, in the 5.9.0 work project (`PluginCheck.uproject`, which holds only this plugin
and an empty game module):

1. `UnrealEditor-Cmd PluginCheck.uproject -run=NodeLangCheck -path=Plugins/UnrealNodeLang/Examples -unattended -nullrhi`
2. `Examples/door.quest.ng` copied to `Saved/bad.quest.ng` with the `)` at the end of the `key` line deleted, then the
   same command with `-path=Saved/bad.quest.ng`.
3. `UnrealNodeLangCompiler` added to `PluginCheck.Build.cs` (and `UnrealNodeLangEditor` for editor targets only), and
   a file in the game module holding, pasted as written: the README's reader (step 3) and the C++ of
   `docs/getting-started.md` setups 2, 3 and 4; setup 3 behind a console command `quickstart.nlx` that logs its result.
   The editor target built.
4. `UnrealEditor-Cmd PluginCheck.uproject -unattended -nullrhi -ExecCmds="quickstart.nlx, Automation RunTests NodeLang.Examples.QuickStart, Quit"`

## Result

- `check_plugin.py`, on both engines: `ok build: PluginCheckEditor Linux Development, PluginCheck Linux Development,
  PluginCheck Linux Shipping`, then `ok tests [NodeLang.]: 50 of 50 passed, exit 0`.
- `BuildPlugin -StrictIncludes`: `BUILD SUCCESSFUL` for UnrealEditor, UnrealGame Development and UnrealGame Shipping.
  The first run failed: `NodeLangDialect.cpp` used `FTextProperty` without including `UObject/TextProperty.h`, which a
  unity build had hidden; the include was added. The package showed that `Config/` was not packaged, so the redirects
  would not have shipped; `Config/FilterPlugin.ini` now lists `Config/DefaultUnrealNodeLang.ini`, and the next package
  holds it.
- Quick start step 1: exit 0, no diagnostic. Step 2: exit 1 and
  `LogNodeLangCheck: Display: .../Saved/bad.quest.ng:6: error: missing ')'`.
- Step 3: `Result: Succeeded`. The first build of the getting-started NLX example compiled, but the expression was
  rejected: the page said `alarm && distance < 500`, and NLX spells it `alarm and distance < 500` (`&&` is NLX0004).
  The page was corrected; with it: `NLX quick start: compiled=1 ok=1 result=1 errors=0`.
- Step 4: `NodeLang.Examples.QuickStart`: `ReadsTheExampleFile` and `ReportsAMistakeWithItsLine` passed.

## Not shown

- Win64 and Mac: neither was built for 0.8.0. 5.8.4: `check_plugin.py` only, no strict-includes build or quick start.
- The folder watcher (setup 4) was compiled, not run on a changing folder; its behaviour is the `NodeLang.Editor` specs.
- The VS Code extension was not installed here; the library's own tests cover it.
- That the CoreRedirects are applied to an asset saved with the old plugin: this project has no such asset. In the
  project the plugin was developed in, three assets that import `/Script/NodeLang` load and their tests pass, but they
  also pass without the redirects, because a struct's tagged data is found by its name.
- No editor UI was looked at (`-nullrhi` throughout).
