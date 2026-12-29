// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

// The only translation unit of this module that compiles the vendored, std-only nodelang library: the document parser and the
// NLX compiler. NODELANG_SPLIT_RUNTIME leaves the runtime half (environment identity, VM) to the UnrealNodeLang module.
#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "../../ThirdParty/NodeLangLibrary/src/nodelang.cpp"
THIRD_PARTY_INCLUDES_END
