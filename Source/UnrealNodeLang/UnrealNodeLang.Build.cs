// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

using UnrealBuildTool;

public class UnrealNodeLang : ModuleRules
{
	public UnrealNodeLang(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bEnableExceptions = false;

		// The runtime half. FNodeLangExpr programs (reflected structs in imported assets), the environment that
		// checks their hash and the VM. Nothing here parses; the parser and the NLX compiler are UnrealNodeLangCompiler.
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject" });
		// std-only library, runtime half only: compiled by Private/NodeLangRuntimeLibrary.cpp, never in Public/ headers.
		PrivateDependencyModuleNames.AddRange(new string[] { "NodeLangLibrary" });
	}
}