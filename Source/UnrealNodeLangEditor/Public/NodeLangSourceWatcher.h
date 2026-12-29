// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "NodeLangDocument.h"

/**
 * Debounced watcher for NodeLang source files. Directory events are collected, deduplicated and sorted, and one
 * OnSourcesChanged broadcast follows once the directories have been quiet for the debounce interval.
 * Consumers subscribe and decide what a change means; the watcher knows only file suffixes.
 */
class UNREALNODELANGEDITOR_API FNodeLangSourceWatcher
{
public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnSourcesChanged, const TArray<FString>& /*SortedUniquePaths*/);

	/** Suffixes are matched case-insensitively against the full file name, e.g. ".dlg.ng". An empty list accepts every `.ng` file. */
	explicit FNodeLangSourceWatcher(TArray<FString> InSuffixes = {}, double InDebounceSeconds = 0.5);
	~FNodeLangSourceWatcher();

	FNodeLangSourceWatcher(const FNodeLangSourceWatcher&) = delete;
	FNodeLangSourceWatcher& operator=(const FNodeLangSourceWatcher&) = delete;

	FOnSourcesChanged& OnSourcesChanged() { return SourcesChanged; }

	/** Starts watching a directory tree with IDirectoryWatcher and starts the ticker. Returns false when the editor has no directory watcher. */
	bool WatchDirectory(const FString& Directory);
	/** Releases every directory handle and the ticker. Safe to call twice. */
	void Shutdown();

	void SetDebounceSeconds(double Seconds) { DebounceSeconds = Seconds; }
	double GetDebounceSeconds() const { return DebounceSeconds; }
	int32 NumWatchedDirectories() const { return Handles.Num(); }
	bool IsTicking() const { return TickHandle.IsValid(); }

	/** Entry used by the directory callback; also the seam for tests. Paths that do not match a suffix are ignored. */
	void NotifyChanged(const FString& Path, double NowSeconds);
	/** Broadcasts when changes are pending and the debounce has elapsed at `NowSeconds`. Returns true when it broadcast. */
	bool Pump(double NowSeconds);

	/** Parses each file and writes its envelope diagnostics to the `NodeLang` message log. Returns the number of errors. */
	static int32 ReportDiagnostics(const TArray<FString>& Paths);
	static const FName MessageLogName;

private:
	bool Matches(const FString& Path) const;
	bool OnTick(float DeltaTime);

	struct FHandle
	{
		FString Directory;
		FDelegateHandle Handle;
	};

	TArray<FString> Suffixes;
	double DebounceSeconds;
	TSet<FString> Pending;
	double LastChange = 0.0;
	TArray<FHandle> Handles;
	FTSTicker::FDelegateHandle TickHandle;
	FOnSourcesChanged SourcesChanged;
};
