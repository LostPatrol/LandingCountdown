// Compile the editor commandlet that generates the standalone Blueprint Pak.
using UnrealBuildTool;

public class FSD : ModuleRules
{
    // Only the generated assets are shipped.
    public FSD(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "UnrealEd", "BlueprintGraph", "KismetCompiler", "AssetRegistry", "UMG", "SlateCore", "Slate", "SlateNullRenderer"
        });
    }
}
