// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "NodeLangCheckCommandlet.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NodeLang.h"

DEFINE_LOG_CATEGORY_STATIC(LogNodeLangCheck, Log, All);

UNodeLangCheckCommandlet::UNodeLangCheckCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

/** `-run=NodeLangCheckCommandlet -path=<file|dir>`: parses every `.ng` file and prints envelope diagnostics. Dialect meaning is never checked here. */
int32 UNodeLangCheckCommandlet::Main(const FString& Params)
{
	FString Path;
	if (!FParse::Value(*Params, TEXT("path="), Path, false)) { UE_LOG(LogNodeLangCheck, Error, TEXT("usage: -path=<file|dir>")); return 2; }
	Path = Path.TrimQuotes();
	if (FPaths::IsRelative(Path)) Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), Path);
	TArray<FString> Files;
	if (FPaths::FileExists(Path)) Files.Add(Path);
	else if (FPaths::DirectoryExists(Path)) IFileManager::Get().FindFilesRecursive(Files, *Path, TEXT("*.ng"), true, false);
	else { UE_LOG(LogNodeLangCheck, Error, TEXT("%s: no such file or directory"), *Path); return 2; }
	Files.Sort();
	int32 Errors = 0;
	for (const FString& File : Files)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *File)) { UE_LOG(LogNodeLangCheck, Error, TEXT("%s: cannot read the file"), *File); ++Errors; continue; }
		FNodeLangDocument Document;
		TArray<FNodeLangDiagnostic> Diagnostics;
		if (!FNodeLang::Parse(Bytes, File, Document, Diagnostics)) ++Errors;
		for (const FNodeLangDiagnostic& Diagnostic : Diagnostics) UE_LOG(LogNodeLangCheck, Display, TEXT("%s"), *Diagnostic.ToString());
	}
	return Errors == 0 ? 0 : 1;
}
