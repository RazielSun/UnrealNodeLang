// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "Misc/AutomationTest.h"
#if WITH_AUTOMATION_TESTS
#include "CQTest.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "NodeLangDialect.h"

// The dialect reader shown in README.md (Quick start), run on Examples/door.quest.ng. Change the two together.
namespace NodeLangQuickStart
{
	struct FQuestStep
	{
		FString Name;
		FString Title;
		FString After;
		int32 Reward = 0;
	};

	bool ReadQuest(const FString& Text, const FString& File, TArray<FQuestStep>& OutSteps, TArray<FNodeLangDiagnostic>& OutDiags)
	{
		FNodeLangDocument Doc;
		FNodeLang::Parse(Text, File, Doc, OutDiags);
		FNodeLangDialect Dialect(FNodeLangHeaderRule(TEXT("quest")), File, OutDiags);
		Dialect.CheckHeader(Doc);
		Dialect.Forbid(Doc, ENodeLangConstruct::Blocks | ENodeLangConstruct::Bodies | ENodeLangConstruct::Edges);

		TSet<FString> Known;
		for (const FNodeLangDecl& Decl : Doc.Decls)
		{
			if (Decl.Callee != TEXT("Step"))
			{
				Dialect.Error(Decl.CalleeLocation, FString::Printf(TEXT("unknown node type '%s'"), *Decl.Callee));
				continue;
			}
			FQuestStep& Step = OutSteps.AddDefaulted_GetRef();
			Step.Name = Decl.Name;
			for (const FNodeLangArg& Arg : Decl.Args)
			{
				if (!Arg.IsNamed()) Step.Title = Arg.Value.Text;
				else if (Arg.Name == TEXT("reward")) Step.Reward = static_cast<int32>(Arg.Value.Number);
				else if (Arg.Name == TEXT("after") && Known.Contains(Arg.Value.Text)) Step.After = Arg.Value.Text;
				else Dialect.Error(Arg.Location, FString::Printf(TEXT("bad argument '%s'"), *Arg.Name));
			}
			Known.Add(Step.Name);
		}
		return !Dialect.HasErrors();
	}
}

TEST_CLASS_WITH_FLAGS(FNodeLangQuickStartSpec, "NodeLang.Examples.QuickStart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	TEST_METHOD(ReadsTheExampleFile)
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealNodeLang"));
		ASSERT_THAT(IsTrue(Plugin.IsValid()));
		FString Text;
		ASSERT_THAT(IsTrue(FFileHelper::LoadFileToString(Text, *(Plugin->GetBaseDir() / TEXT("Examples/door.quest.ng")))));
		TArray<NodeLangQuickStart::FQuestStep> Steps;
		TArray<FNodeLangDiagnostic> Diags;
		ASSERT_THAT(IsTrue(NodeLangQuickStart::ReadQuest(Text, TEXT("door.quest.ng"), Steps, Diags)));
		ASSERT_THAT(AreEqual(3, Steps.Num()));
		ASSERT_THAT(AreEqual(FString(TEXT("Open the door")), Steps[2].Title));
		ASSERT_THAT(AreEqual(FString(TEXT("key")), Steps[2].After));
		ASSERT_THAT(AreEqual(50, Steps[2].Reward));
	}

	TEST_METHOD(ReportsAMistakeWithItsLine)
	{
		TArray<NodeLangQuickStart::FQuestStep> Steps;
		TArray<FNodeLangDiagnostic> Diags;
		ASSERT_THAT(IsFalse(NodeLangQuickStart::ReadQuest(TEXT("#! nodelang 0.5 quest\na = Step(\"A\", after: nowhere)\n"), TEXT("bad.quest.ng"), Steps, Diags)));
		ASSERT_THAT(AreEqual(1, Diags.Num()));
		ASSERT_THAT(AreEqual(2, Diags[0].Line));
	}
};
#endif
