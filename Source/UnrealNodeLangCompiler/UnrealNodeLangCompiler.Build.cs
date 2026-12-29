// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

using UnrealBuildTool;

public class UnrealNodeLangCompiler : ModuleRules
{
	public UnrealNodeLangCompiler(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bEnableExceptions = false;

		// The compiler half. The NodeLang document parser (FNodeLang, FNodeLangDocument, FNodeLangWriter) and the NLX
		// compiler (NodeLangCompileExpr, NodeLangParseExprTree, NodeLangFormatExpr). Programs it produces run in UnrealNodeLang.
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "UnrealNodeLang" });
		// std-only library, compiler half: compiled by Private/NodeLangLibrary.cpp, never exposed through Public/ headers.
		PrivateDependencyModuleNames.AddRange(new string[] { "NodeLangLibrary" });
		// The runtime half (environment hash, VM) is UnrealNodeLang's, imported, not compiled here.
		PrivateDefinitions.Add("NODELANG_SPLIT_RUNTIME=1");
	}
}