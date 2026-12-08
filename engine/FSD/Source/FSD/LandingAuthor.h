// Generate a mission-local probe and filter the registry to its cooked assets.
#pragma once

#include "Blueprint/UserWidget.h"
#include "Commandlets/Commandlet.h"
#include "LandingAuthor.generated.h"

// Provide a concrete user widget for the authoring-only fuel projection check.
UCLASS()
class ULandingFuelProjectionFixture : public UUserWidget
{
    GENERATED_BODY()

public:
    // Give the source and its local clone the same native Canvas and text slot.
    bool Initialize() override;
};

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
