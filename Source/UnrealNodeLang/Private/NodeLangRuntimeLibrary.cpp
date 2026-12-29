// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

// The only translation unit of this module that compiles the vendored, std-only nodelang library: its runtime half
// (environment identity and the NLX VM). The document parser and the NLX compiler are UnrealNodeLangCompiler's.
#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "../../ThirdParty/NodeLangLibrary/src/nlx_runtime.cpp"
THIRD_PARTY_INCLUDES_END