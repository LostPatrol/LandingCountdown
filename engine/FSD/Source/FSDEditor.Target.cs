// Build the local Blueprint authoring tools with the stock FSD script namespace.
using UnrealBuildTool;

public class FSDEditorTarget : TargetRules
{
    // The cooked output runs against the game's own FSD module.
    public FSDEditorTarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V2;
        ExtraModuleNames.Add("FSD");
    }
}
