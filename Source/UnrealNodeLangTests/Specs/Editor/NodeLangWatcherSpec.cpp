// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "Misc/AutomationTest.h"
#if WITH_AUTOMATION_TESTS && WITH_EDITOR
#include "CQTest.h"
#include "NodeLangSourceWatcher.h"

TEST_CLASS_WITH_FLAGS(FNodeLangWatcherSpec, "NodeLang.Editor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	TEST_METHOD(DebounceCoalesces)
	{
		FNodeLangSourceWatcher Watcher({TEXT(".dlg.ng"), TEXT(".director.ng")}, 0.5);
		TArray<TArray<FString>> Broadcasts;
		Watcher.OnSourcesChanged().AddLambda([&Broadcasts](const TArray<FString>& Paths) { Broadcasts.Add(Paths); });
		Watcher.NotifyChanged(TEXT("/tmp/nl/b.dlg.ng"), 10.0);
		Watcher.NotifyChanged(TEXT("/tmp/nl/a.director.ng"), 10.1);
		Watcher.NotifyChanged(TEXT("/tmp/nl/b.dlg.ng"), 10.2);
		Watcher.NotifyChanged(TEXT("/tmp/nl/readme.txt"), 10.3);
		ASSERT_THAT(IsFalse(Watcher.Pump(10.5)));
		ASSERT_THAT(AreEqual(0, Broadcasts.Num()));
		Watcher.NotifyChanged(TEXT("/tmp/nl/b.dlg.ng"), 10.6);
		ASSERT_THAT(IsFalse(Watcher.Pump(11.0)));
		ASSERT_THAT(IsTrue(Watcher.Pump(11.2)));
		ASSERT_THAT(AreEqual(1, Broadcasts.Num()));
		ASSERT_THAT(AreEqual(2, Broadcasts[0].Num()));
		ASSERT_THAT(IsTrue(Broadcasts[0][0].EndsWith(TEXT("a.director.ng"))));
		ASSERT_THAT(IsTrue(Broadcasts[0][1].EndsWith(TEXT("b.dlg.ng"))));
		ASSERT_THAT(IsFalse(Watcher.Pump(20.0)));
	}

	TEST_METHOD(ShutdownReleases)
	{
		FNodeLangSourceWatcher Watcher({TEXT(".ng")}, 0.5);
		const bool bWatching = Watcher.WatchDirectory(FPaths::ProjectSavedDir());
		if (bWatching)
		{
			ASSERT_THAT(AreEqual(1, Watcher.NumWatchedDirectories()));
			ASSERT_THAT(IsTrue(Watcher.IsTicking()));
		}
		Watcher.NotifyChanged(TEXT("/tmp/nl/x.ng"), 1.0);
		Watcher.Shutdown();
		ASSERT_THAT(AreEqual(0, Watcher.NumWatchedDirectories()));
		ASSERT_THAT(IsFalse(Watcher.IsTicking()));
		ASSERT_THAT(IsFalse(Watcher.Pump(100.0)));
		Watcher.Shutdown();
	}
};
#endif
