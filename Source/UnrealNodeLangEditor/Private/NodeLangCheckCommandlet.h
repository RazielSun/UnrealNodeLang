// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "NodeLangCheckCommandlet.generated.h"

UCLASS()
class UNodeLangCheckCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UNodeLangCheckCommandlet();
	virtual int32 Main(const FString& Params) override;
};
