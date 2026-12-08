// Dim the stock ammo beacon's upper halo while retaining the original digit shading.

constexpr TCHAR AmmoBloomWindow[] = TEXT("M_AmmoBloomWindow"); // Cooked post-process material owned by the mod.

// UE 4.27 registers this expression without exporting its C++ StaticClass symbol.
UMaterialExpressionSceneTexture* MakePostProcessSceneInput(UMaterial* Material, ESceneTextureId Id)
{
    auto* Class = FindObject<UClass>(nullptr, TEXT("/Script/Engine.MaterialExpressionSceneTexture"));
    check(Class);
    auto* Input = static_cast<UMaterialExpressionSceneTexture*>(NewObject<UMaterialExpression>(Material, Class));
    Input->SceneTextureId = Id;
    return Input;
}

// Attenuate the bright spill above the projector with a broad, world-anchored taper.
UMaterial* MakeAmmoBloomWindow()
{
    auto* Package = CreatePackage(*(FString(Mount) + AmmoBloomWindow));
    auto* Material = NewObject<UMaterial>(Package, AmmoBloomWindow, RF_Public | RF_Standalone);
    Material->MaterialDomain = MD_PostProcess;
    Material->BlendableLocation = BL_AfterTonemapping;
    Material->bIsBlendable = false; // Each active marker supplies its own world location.

    auto* Anchor = NewObject<UMaterialExpressionVectorParameter>(Material);
    Anchor->ParameterName = TEXT("Anchor");
    auto* Original = MakePostProcessSceneInput(Material, PPI_PostProcessInput0);
    auto* WithoutBloom = MakePostProcessSceneInput(Material, PPI_PostProcessInput2);
    auto* Window = NewObject<UMaterialExpressionCustom>(Material);
    Window->Description = TEXT("Gradually dim the upper stock beacon halo");
    Window->OutputType = CMOT_Float3;
    Window->Code = TEXT(R"(
float3 translatedAnchor = AnchorPoint.rgb + ResolvedView.PreViewTranslation;
float4 baseClip = mul(float4(translatedAnchor, 1), ResolvedView.TranslatedWorldToClip);
float3 current = OriginalColor.rgb;
if (baseClip.w <= 10) return current;

// Project the halo's scale from the attached marker, at the gap above the stock symbol.
float2 origin = baseClip.xy / baseClip.w * float2(0.5, -0.5) + 0.5;
float4 topClip = mul(float4(translatedAnchor + float3(0, 0, 124), 1), ResolvedView.TranslatedWorldToClip);
float span = max(origin.y - (0.5 - topClip.y / max(topClip.w, 10) * 0.5), 0.001);
float halfWidth = max(abs(ResolvedView.ViewToClip[0][0]) * 71 / baseClip.w, 0.001);
float2 uv = GetViewportUV(Parameters);
float x = abs(uv.x - origin.x) / halfWidth;
float above = (origin.y - uv.y) / span;
float heightWeight = smoothstep(0.02, 0.39, above) * (1 - smoothstep(0.72, 1.19, above));
float widthWeight = 1 - smoothstep(0.12, 1.08, x);
float feather = heightWeight * widthWeight;
if (feather <= 0) return current;

// Check the unbloomed stock symbol below the digits. Warm glows and digits alone
// cannot trigger the taper. Off-center taps also see the symbol when it is edge-on.
struct FBeaconProbe
{
    float Read(float2 viewportUV, float exposure)
    {
        float2 uv = saturate(viewportUV);
        float3 before = SceneTextureLookup(ViewportUVToSceneTextureUV(uv, PPI_PostProcessInput2), PPI_PostProcessInput2, false).rgb;
        return min(before.r, min(before.g, before.b)) * exposure;
    }
};
FBeaconProbe probe;
float exposure = ResolvedView.OneOverPreExposure;
float2 center = origin + float2(0, span * 0.24);
float2 side = float2(halfWidth * 0.054, 0);
float middle = max(probe.Read(center, exposure), max(probe.Read(center - side, exposure), probe.Read(center + side, exposure)));
float top = probe.Read(origin + float2(0, span * 0.15), exposure);
float bottom = probe.Read(origin + float2(0, span * 0.39), exposure);
float stockPulse = smoothstep(0.10, 0.50, max(middle, max(top, bottom)));
if (stockPulse <= 0) return current;

// Estimate the light added by bloom without regrading the digit strokes or flattening the halo.
float3 source = max(UnbloomedColor.rgb * exposure, 0);
float3 clean = saturate(source * (2.51 * source + 0.03) / (source * (2.43 * source + 0.59) + 0.14));
float3 spill = max(current - clean, 0);
float neutralSpill = min(spill.r, min(spill.g, spill.b));
float peakSpill = max(spill.r, max(spill.g, spill.b));
float whiteShare = saturate(1.8 * neutralSpill / max(peakSpill, 0.025));
float directLight = max(source.r, max(source.g, source.b));
float protectGlyph = smoothstep(0.12, 0.95, directLight);
float upperHaloDimming = 0.84; // Peak reduction of the identified spill, leaving its shape visible.
float amount = upperHaloDimming * feather * stockPulse * whiteShare * (1 - protectGlyph);
return current - spill * amount;
)");
    const TPair<const TCHAR*, UMaterialExpression*> Inputs[] = {
        TPair<const TCHAR*, UMaterialExpression*>(TEXT("AnchorPoint"), Anchor),
        TPair<const TCHAR*, UMaterialExpression*>(TEXT("OriginalColor"), Original),
        TPair<const TCHAR*, UMaterialExpression*>(TEXT("UnbloomedColor"), WithoutBloom),
    };
    for (const auto& Source : Inputs)
    {
        auto& Input = Window->Inputs.AddDefaulted_GetRef();
        Input.InputName = Source.Key;
        Input.Input.Connect(0, Source.Value);
    }
    Material->EmissiveColor.Connect(0, Window);
    Material->Expressions = { Anchor, Original, WithoutBloom, Window };
    Material->PostEditChange();
    SaveAsset(Material);
    return Material;
}

// The post-process component lives only as long as its local countdown marker.
void AddAmmoBloomWindow(USimpleConstructionScript* SCS, USCS_Node* Root)
{
    auto* Node = SCS->CreateNode(UPostProcessComponent::StaticClass(), TEXT("AmmoBloomWindow"));
    auto* Component = CastChecked<UPostProcessComponent>(Node->ComponentTemplate);
    Component->bEnabled = false;
    Component->bUnbound = true;
    Component->Priority = 1.0f;
    Root->AddChildNode(Node);
}

// Anchor the window to the attached numeral as the beacon animates into position.
UEdGraphPin* SetAmmoBloomAnchor(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* MID)
{
    auto* AnchorPosition = Out(Call(Graph, AActor::StaticClass(), TEXT("K2_GetActorLocation")));
    auto* Position = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakVector"));
    Wire(AnchorPosition, Position, TEXT("InVec"));
    auto* Anchor = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeColor"));
    Wire(Pin(Position, TEXT("X")), Anchor, TEXT("R"));
    Wire(Pin(Position, TEXT("Y")), Anchor, TEXT("G"));
    Wire(Pin(Position, TEXT("Z")), Anchor, TEXT("B"));
    auto* SetAnchor = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("SetVectorParameterValue"), Exec, MID);
    Pin(SetAnchor, TEXT("ParameterName"))->DefaultValue = TEXT("Anchor");
    Wire(Out(Anchor), SetAnchor, TEXT("Value"));
    return Pin(SetAnchor, TEXT("then"));
}

// Enable the window only after the stock ammo material was bound successfully.
void EnableAmmoBloomWindow(UEdGraph* Graph, UEdGraphPin* Exec, UMaterial* Material)
{
    auto* MID = Call(Graph, UKismetMaterialLibrary::StaticClass(), TEXT("CreateDynamicMaterialInstance"), Exec);
    GetDefault<UEdGraphSchema_K2>()->TrySetDefaultObject(*Pin(MID, TEXT("Parent")), Material);
    auto* Ready = Branch(Graph, Pin(MID, TEXT("then")), Valid(Graph, Out(MID)));
    auto* Saved = Set(Graph, Pin(Ready, TEXT("then")), TEXT("AmmoBloomMID"), Out(MID));
    auto* Component = Read(Graph, TEXT("AmmoBloomWindow"));
    auto* Add = Call(Graph, UPostProcessComponent::StaticClass(), TEXT("AddOrUpdateBlendable"), SetAmmoBloomAnchor(Graph, Saved, Out(MID)), Component);
    Wire(Out(MID), Add, TEXT("InBlendableObject"));
    auto* Enable = Variable<UK2Node_VariableSet>(Graph, TEXT("bEnabled"), UPostProcessComponent::StaticClass(), Component);
    Wire(Pin(Add, TEXT("then")), Enable, TEXT("execute"));
    Pin(Enable, TEXT("bEnabled"))->DefaultValue = TEXT("true");
}
