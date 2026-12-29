// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

using UnrealBuildTool;
using System.IO;

public class NodeLangLibrary : ModuleRules
{
	public NodeLangLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;
		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));

		// The settings of this copy (include/nodelang/config.hpp), the same for both modules that compile it: a namespace
		// of its own, and the runtime half exported by the UnrealNodeLang module.
		PublicDefinitions.Add("NODELANG_NAMESPACE=nodelang_ue");
		PublicDefinitions.Add("NODELANG_RUNTIME_API=UNREALNODELANG_API");
	}
}
