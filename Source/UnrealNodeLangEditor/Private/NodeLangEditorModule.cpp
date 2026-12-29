// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#include "NodeLangEditorModule.h"

#include "MessageLogModule.h"
#include "Modules/ModuleManager.h"
#include "NodeLangSourceWatcher.h"

void FNodeLangEditorModule::StartupModule()
{
	FMessageLogModule& MessageLog = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
	MessageLog.RegisterLogListing(FNodeLangSourceWatcher::MessageLogName, NSLOCTEXT("NodeLangEditor", "LogLabel", "NodeLang"));
}

void FNodeLangEditorModule::ShutdownModule()
{
	if (FModuleManager::Get().IsModuleLoaded("MessageLog"))
	{
		FModuleManager::GetModuleChecked<FMessageLogModule>("MessageLog").UnregisterLogListing(FNodeLangSourceWatcher::MessageLogName);
	}
}

IMPLEMENT_MODULE(FNodeLangEditorModule, UnrealNodeLangEditor)
