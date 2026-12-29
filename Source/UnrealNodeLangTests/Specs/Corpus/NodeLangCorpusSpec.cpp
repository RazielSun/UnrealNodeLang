// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "Misc/AutomationTest.h"
#if WITH_AUTOMATION_TESTS
#include "CQTest.h"
#include "Support/NodeLangTestUtils.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace FNodeLangCorpusSpecPrivate
{
	using namespace NodeLangTest;

	FString CorpusDir()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealNodeLang"));
		return Plugin.IsValid() ? Plugin->GetBaseDir() / TEXT("Source/ThirdParty/NodeLangLibrary/spec/corpus") : FString();
	}

	/** `err_*` and `*_future` must fail, everything else must parse clean (the library test uses the same rule). */
	bool ExpectsFailure(const FString& Stem)
	{
		return Stem.StartsWith(TEXT("err_")) || Stem.EndsWith(TEXT("_future"));
	}

	/** Compares the first golden diagnostic (line and message) with the first parsed one; empty = equal. */
	FString CompareDiagnostics(const FString& Name, const TSharedPtr<FJsonObject>& Golden, const TArray<FNodeLangDiagnostic>& Diags)
	{
		const TArray<TSharedPtr<FJsonValue>>* GoldenDiags = nullptr;
		if (!Golden->TryGetArrayField(TEXT("diags"), GoldenDiags)) return Name + TEXT(": golden has no diags");
		if (GoldenDiags->IsEmpty()) return Diags.IsEmpty() ? FString() : Name + TEXT(": unexpected diagnostic");
		if (Diags.IsEmpty()) return Name + TEXT(": missing diagnostic");

		const TSharedPtr<FJsonObject> First = (*GoldenDiags)[0]->AsObject();
		FString Message;
		if (static_cast<int32>(First->GetNumberField(TEXT("line"))) != Diags[0].Line) return Name + TEXT(": first diagnostic line differs");
		if (First->TryGetStringField(TEXT("message"), Message) && Message != Diags[0].Message) return Name + TEXT(": first diagnostic message differs");
		return FString();
	}

	/** Returns an empty string when the file matches its golden, otherwise the reason. */
	FString CompareOne(const FString& Dir, const FString& Name)
	{
		const FString Stem = FPaths::GetBaseFilename(Name);
		TArray<uint8> Bytes;
		FString GoldenText;
		if (!FFileHelper::LoadFileToArray(Bytes, *(Dir / Name))) return Name + TEXT(": unreadable");
		if (!FFileHelper::LoadFileToString(GoldenText, *(Dir / Stem + TEXT(".json")))) return Name + TEXT(": golden missing");

		FNodeLangDocument Doc;
		TArray<FNodeLangDiagnostic> Diags;
		const bool bOk = FNodeLang::Parse(Bytes, Name, Doc, Diags);
		if (bOk == ExpectsFailure(Stem)) return Name + TEXT(": wrong outcome");

		TSharedPtr<FJsonObject> Golden;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(GoldenText), Golden) || !Golden.IsValid()) return Name + TEXT(": golden is not JSON");
		return CompareDiagnostics(Name, Golden, Diags);
	}
}

TEST_CLASS_WITH_FLAGS(FNodeLangCorpusSpec, "NodeLang.Corpus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	TEST_METHOD(All)
	{
		using namespace FNodeLangCorpusSpecPrivate;
		const FString Dir = CorpusDir();
		ASSERT_THAT(IsFalse(Dir.IsEmpty(), TEXT("UnrealNodeLang plugin not found")));
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.ng")), true, false);
		ASSERT_THAT(IsTrue(Files.Num() >= 19, TEXT("corpus is missing")));
		for (const FString& File : Files)
		{
			const FString Problem = CompareOne(Dir, File);
			ASSERT_THAT(IsTrue(Problem.IsEmpty(), *Problem));
		}
	}
};
#endif
