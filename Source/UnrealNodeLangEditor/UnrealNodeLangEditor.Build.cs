// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

using UnrealBuildTool;

public class UnrealNodeLangEditor : ModuleRules
{
	public UnrealNodeLangEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Editor-only tooling: no runtime module depends on this one, and the editor dependencies stay private.
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "UnrealNodeLangCompiler" });
		PrivateDependencyModuleNames.AddRange(new string[] { "CoreUObject", "Engine", "DirectoryWatcher", "MessageLog", "UnrealEd", "UnrealNodeLang", "UnrealNodeLangCompiler" });
	}
}
