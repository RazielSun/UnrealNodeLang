// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

using UnrealBuildTool;

public class UnrealNodeLangTests : ModuleRules
{
	public UnrealNodeLangTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Unity off on purpose: every spec's `namespace F<File>Private` + `using namespace` collides once concatenated.
		bUseUnity = false;

		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Specs"));

		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "Projects", "Json", "UnrealNodeLang", "UnrealNodeLangCompiler", "UnrealNodeLangEditor", "CQTest" });
	}
}
