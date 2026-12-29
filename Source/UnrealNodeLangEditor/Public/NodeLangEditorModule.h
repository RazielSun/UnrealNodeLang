// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

/**
 * Registers the `NodeLang` message log. A host that wants live diagnostics owns its own FNodeLangSourceWatcher with its
 * directories (DirectorLabEditor does); the shared watcher nobody gave a directory was removed.
 */
class UNREALNODELANGEDITOR_API FNodeLangEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
