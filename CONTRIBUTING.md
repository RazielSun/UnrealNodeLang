# Contributing

- **Questions and bugs:** open an issue on GitHub. For a bug give the plugin version, the engine version, the platform
  and the smallest `.ng` text (and the C++ of your dialect, if it is involved) that shows it.
- **Parser, NLX, command line, VS Code:** they belong to the [nodelang](https://github.com/RazielSun/nodelang) library.
  `Source/ThirdParty/NodeLangLibrary` is a copy of it, so send those changes to the library's repository; they arrive
  here with its next version.

## Making a change

1. Read [AGENTS.md](AGENTS.md): the rules hold for people too.
2. Add a test in `Source/UnrealNodeLangTests/Specs/<Folder>/` (it registers `NodeLang.<Folder>.*`).
3. Run `python3 Tools/check_plugin.py --engine <engine root>` on Unreal Engine 5.8 and 5.9, or say which one you have.
   It builds the plugin alone in a throwaway project (editor, Development, Shipping) and runs every `NodeLang.` test.
4. Describe a visible change in [CHANGELOG.md](CHANGELOG.md). A public API change also bumps `NodeLangVersion.h`; a
   renamed reflected type needs a redirect in `Config/DefaultUnrealNodeLang.ini`.
5. In the pull request, say what you ran and what you could not check.

**Where a pull request goes.** This repository is exported from a private one, where UnrealNodeLang is developed. Pull requests
are welcome: a merged one is applied there and comes back with the next export, so its commit here may be replaced by
the export's.

Contributions are licensed under [MIT](LICENSE). There is no CLA.
