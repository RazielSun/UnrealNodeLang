// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "NodeLangSourceWatcher.h"

#include "DirectoryWatcherModule.h"
#include "HAL/PlatformTime.h"
#include "IDirectoryWatcher.h"
#include "Logging/MessageLog.h"
#include "MessageLogModule.h"
#include "IMessageLogListing.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NodeLang.h"

const FName FNodeLangSourceWatcher::MessageLogName(TEXT("NodeLang"));

FNodeLangSourceWatcher::FNodeLangSourceWatcher(TArray<FString> InSuffixes, double InDebounceSeconds)
	: Suffixes(MoveTemp(InSuffixes)), DebounceSeconds(InDebounceSeconds)
{
}

FNodeLangSourceWatcher::~FNodeLangSourceWatcher()
{
	Shutdown();
}

bool FNodeLangSourceWatcher::Matches(const FString& Path) const
{
	if (Suffixes.IsEmpty()) return Path.EndsWith(TEXT(".ng"), ESearchCase::IgnoreCase);
	for (const FString& Suffix : Suffixes)
	{
		if (Path.EndsWith(Suffix, ESearchCase::IgnoreCase)) return true;
	}
	return false;
}

bool FNodeLangSourceWatcher::WatchDirectory(const FString& Directory)
{
	if (!FModuleManager::Get().IsModuleLoaded("DirectoryWatcher") && !FModuleManager::Get().LoadModule("DirectoryWatcher")) return false;
	IDirectoryWatcher* Watcher = FModuleManager::GetModuleChecked<FDirectoryWatcherModule>("DirectoryWatcher").Get();
	if (!Watcher) return false;
	const FString Full = FPaths::ConvertRelativePathToFull(Directory);
	FHandle Entry;
	Entry.Directory = Full;
	const bool bOk = Watcher->RegisterDirectoryChangedCallback_Handle(Full,
		IDirectoryWatcher::FDirectoryChanged::CreateLambda([this](const TArray<FFileChangeData>& Changes)
		{
			const double Now = FPlatformTime::Seconds();
			for (const FFileChangeData& Change : Changes) NotifyChanged(Change.Filename, Now);
		}),
		Entry.Handle, IDirectoryWatcher::WatchOptions::IncludeDirectoryChanges);
	if (!bOk) return false;
	Handles.Add(MoveTemp(Entry));
	if (!TickHandle.IsValid()) TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FNodeLangSourceWatcher::OnTick), 0.1f);
	return true;
}

void FNodeLangSourceWatcher::Shutdown()
{
	if (TickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		TickHandle.Reset();
	}
	if (!Handles.IsEmpty() && FModuleManager::Get().IsModuleLoaded("DirectoryWatcher"))
	{
		if (IDirectoryWatcher* Watcher = FModuleManager::GetModuleChecked<FDirectoryWatcherModule>("DirectoryWatcher").Get())
		{
			for (const FHandle& Entry : Handles) Watcher->UnregisterDirectoryChangedCallback_Handle(Entry.Directory, Entry.Handle);
		}
	}
	Handles.Reset();
	Pending.Reset();
}

void FNodeLangSourceWatcher::NotifyChanged(const FString& Path, double NowSeconds)
{
	if (!Matches(Path)) return;
	Pending.Add(FPaths::ConvertRelativePathToFull(Path));
	LastChange = NowSeconds;
}

bool FNodeLangSourceWatcher::Pump(double NowSeconds)
{
	if (Pending.IsEmpty() || NowSeconds - LastChange < DebounceSeconds) return false;
	TArray<FString> Paths = Pending.Array();
	Pending.Reset();
	Paths.Sort();
	SourcesChanged.Broadcast(Paths);
	return true;
}

bool FNodeLangSourceWatcher::OnTick(float)
{
	Pump(FPlatformTime::Seconds());
	return true;
}

int32 FNodeLangSourceWatcher::ReportDiagnostics(const TArray<FString>& Paths)
{
	// Each report replaces the previous one instead of appending to it.
	if (FModuleManager::Get().IsModuleLoaded("MessageLog"))
	{
		FModuleManager::GetModuleChecked<FMessageLogModule>("MessageLog").GetLogListing(MessageLogName)->ClearMessages();
	}
	FMessageLog Log(MessageLogName);
	int32 Errors = 0;
	for (const FString& Path : Paths)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path))
		{
			// An unreadable file is an error, never a silent skip.
			Log.Error(FText::Format(NSLOCTEXT("NodeLangEditor", "Unreadable", "{0}: cannot read the file"), FText::FromString(Path)));
			++Errors;
			continue;
		}
		FNodeLangDocument Document;
		TArray<FNodeLangDiagnostic> Diagnostics;
		FNodeLang::Parse(Bytes, Path, Document, Diagnostics);
		for (const FNodeLangDiagnostic& Diagnostic : Diagnostics)
		{
			const FText Text = FText::FromString(Diagnostic.ToString());
			if (Diagnostic.Severity == ENodeLangSeverity::Error) { Log.Error(Text); ++Errors; }
			else Log.Warning(Text);
		}
	}
	return Errors;
}
