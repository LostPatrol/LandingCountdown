// Generate a mission-local probe and filter the registry to its cooked assets.
#pragma once

#include "Commandlets/Commandlet.h"
#include "LandingAuthor.generated.h"

UCLASS()
class ULandingAuthorCommandlet : public UCommandlet
{
    GENERATED_BODY()

public:
    // Enable execution in a headless editor process.
    ULandingAuthorCommandlet();

    // Dispatch Blueprint generation or asset registry filtering.
    int32 Main(const FString& Params) override;
};
