// Author the local two-sided countdown and bind it to stock projection components.

// Match only a beacon close to the replicated landing point and leave the stock art a clear gap.
constexpr TCHAR BeaconMatchRadiusSquared[] = TEXT("40000.0"); // 200 cm squared.
constexpr TCHAR ProjectionGap[] = TEXT("4.0"); // Clearance above the fitted projection edge, in cm.
constexpr TCHAR MeshTopInset[] = TEXT("0.25"); // Transparent top of a stock projection, in fractions of its half-height.
constexpr TCHAR TallMeshTopInset[] = TEXT("0.06"); // Tether and barrel designs fill more of their planes.
constexpr TCHAR UnboundHeight[] = TEXT("0.0,0.0,160.0"); // Default when a drop has no visible beacon.
constexpr float DigitWorldSize = 60.75f; // Nominal text size in world units.
constexpr float DefaultMarkerGlow = 2.1f; // Used until a beacon supplies its glow, or when the source is a widget.

// Keep the editor declarations and the local marker class together when building the dispatch graph.
struct FHologramClasses
{
    UClass* Marker;
    UClass* SupplyBeacon;
    UClass* FuelBeacon;
    UClass* PumpPlacement;
};

// Match drops with distinct beacon subclasses, even when several signals share a landing area.
struct FBeaconRoute
{
    const TCHAR* Pod;
    const TCHAR* Beacon;
};

// Pair stock pod and beacon prefixes so nearby drops cannot borrow each other's projection.
constexpr FBeaconRoute AdditionalRoutes[] = {
    { TEXT("BP_ResonanceScannerPod_C"), TEXT("BP_ScannerPod_Beacon_C") },
    { TEXT("BP_SupplyPod_Spawn_C"), TEXT("BP_SupplyPod_Spawn_Beacon_C") },
    { TEXT("BP_LiftPod_C"), TEXT("BP_RocketAttachmentPodBeacon_C") },
    { TEXT("BP_RockCrackerPod_C"), TEXT("BP_RockCrackerPod_Beacon_C") },
    { TEXT("BP_CleanupPod_C"), TEXT("BP_CleanupPod_Beacon_C") },
    { TEXT("BP_CleanupPod_WalkingPlagueHeart_C"), TEXT("BP_CleanupPod_Beacon_WalkingPlagueheart_C") },
    { TEXT("BP_ExpeniteSamplePod_C"), TEXT("BP_SamplePod_Beacon_C") },
    // The event drops the platform carrying the bomb dispenser.
    { TEXT("BP_ExplosiveBarrelDispenser_Platform_C"), TEXT("BP_BarrelDispenserBeacon_C") },
    { TEXT("BP_MorkiteExtractorPod_C"), TEXT("BP_MorkiteExtractorPod_Beacon_C") },
};

// Declare the names used by the cooked stock SCS. The placeholder packages are never shipped.
void AddBeaconComponents(UBlueprint* Beacon, bool bFuel)
{
    auto* SCS = Beacon->SimpleConstructionScript;
    auto* Rotor = SCS->CreateNode(USceneComponent::StaticClass(), bFuel ? TEXT("Hologram") : TEXT("RotatingScene"));
    SCS->AddNode(Rotor);
    Rotor->AddChildNode(bFuel ? SCS->CreateNode(UWidgetComponent::StaticClass(), TEXT("Widget"))
        : SCS->CreateNode(UStaticMeshComponent::StaticClass(), TEXT("Mesh_Hologram1")));
}

// Build a font material with the scan bands and translucent emission of the approved preview.
UMaterial* MakeHologramMaterial()
{
    auto* Package = CreatePackage(*(FString(Mount) + HologramMaterial));
    auto* Material = NewObject<UMaterial>(Package, HologramMaterial, RF_Public | RF_Standalone);
    Material->BlendMode = BLEND_Additive;
    Material->SetShadingModel(MSM_Unlit);

    auto* Font = NewObject<UMaterialExpressionFontSampleParameter>(Material);
    Font->ParameterName = TEXT("Font"); // Text render resolves its offline glyphs through this parameter.
    Font->Font = GetDefault<UTextRenderComponent>()->Font;
    auto* At = NewObject<UMaterialExpressionWorldPosition>(Material);
    auto* Clock = NewObject<UMaterialExpressionTime>(Material);
    auto* Mask = NewObject<UMaterialExpressionCustom>(Material);
    Mask->Description = TEXT("Font and horizontal scan bands");
    Mask->OutputType = CMOT_Float1;
    Mask->Code = TEXT(R"(
float glyph = smoothstep(0.45, 0.56, Glyph);
float position = WorldAt.z * 0.24 + ScanTime * 5.0;
float phase = frac(position);
float band = smoothstep(0.08, 0.20, phase) * (1.0 - smoothstep(0.72, 0.88, phase));
float3 cell = float3(floor(WorldAt.xy * 0.25), floor(position));
float detail = frac(sin(dot(cell, float3(12.9898, 78.233, 37.719))) * 43758.5453);
return glyph * lerp(0.23, 1.0, band) * lerp(0.76, 1.0, detail);
)");
    Mask->Inputs.SetNum(3);
    Mask->Inputs[0].InputName = TEXT("Glyph");
    Mask->Inputs[0].Input.Connect(4, Font); // Alpha output of the distance-field font.
    Mask->Inputs[1].InputName = TEXT("WorldAt");
    Mask->Inputs[1].Input.Connect(0, At);
    Mask->Inputs[2].InputName = TEXT("ScanTime");
    Mask->Inputs[2].Input.Connect(0, Clock);

    auto* Tint = NewObject<UMaterialExpressionVectorParameter>(Material);
    Tint->ParameterName = TEXT("Tint");
    Tint->DefaultValue = FLinearColor(1.0f, 0.50f, 0.0f); // Stock ammo tint before a live source is available.
    auto* Glow = NewObject<UMaterialExpressionScalarParameter>(Material);
    Glow->ParameterName = TEXT("Glow");
    Glow->DefaultValue = DefaultMarkerGlow;
    auto* Emission = NewObject<UMaterialExpressionMultiply>(Material);
    Emission->A.Connect(0, Tint);
    Emission->B.Connect(0, Glow);
    Material->EmissiveColor.Connect(0, Emission);
    Material->Opacity.Connect(0, Mask);
    Material->Expressions = { Font, At, Clock, Mask, Tint, Glow, Emission };
    Material->PostEditChange();
    SaveAsset(Material);
    return Material;
}

// Use opposing single-sided faces so the number is readable behind the rotating beacon.
void AddDigitFace(USimpleConstructionScript* SCS, USCS_Node* Root, UMaterial* Material, const TCHAR* Name, float Yaw)
{
    auto* Node = SCS->CreateNode(UTextRenderComponent::StaticClass(), Name);
    auto* Face = CastChecked<UTextRenderComponent>(Node->ComponentTemplate);
    Face->SetText(FText::GetEmpty());
    Face->SetTextMaterial(Material);
    Face->SetHorizontalAlignment(EHTA_Center);
    Face->SetVerticalAlignment(EVRTA_TextBottom);
    Face->SetWorldSize(DigitWorldSize);
    Face->SetRelativeRotation(FRotator(0.0f, Yaw, 0.0f));
    Face->SetCastShadow(false);
    Root->AddChildNode(Node);
}

// Add a typed object argument to the binding event.
UEdGraphPin* ProjectionArgument(UK2Node_CustomEvent* Event, const TCHAR* Name, UClass* Type)
{
    FEdGraphPinType PinType;
    PinType.PinCategory = UEdGraphSchema_K2::PC_Object;
    PinType.PinSubCategoryObject = Type;
    return Event->CreateUserDefinedPin(FName(Name), PinType, EGPD_Output);
}

// Read world coordinates as named graph outputs.
UK2Node_CallFunction* SplitPosition(UEdGraph* Graph, UEdGraphPin* Location)
{
    auto* Break = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakVector"));
    Wire(Location, Break, TEXT("InVec"));
    return Break;
}

#include "LandingBloomWindow.inl"
#include "LandingAmmoHologram.inl"
#include "LandingFuelHologram.inl"
#include "LandingPumpHologram.inl"

// Bind the marker to the actual rotor after aligning it with the live projection face.
void BuildProjectionBinding(UEdGraph* Graph, UEdGraphPin* Self, UMaterial* BloomWindow)
{
    auto* Bind = Custom(Graph, TEXT("BindProjection"));
    auto* Parent = ProjectionArgument(Bind, TEXT("Rotor"), USceneComponent::StaticClass());
    auto* Surface = ProjectionArgument(Bind, TEXT("Surface"), UPrimitiveComponent::StaticClass());
    auto* Mesh = ProjectionArgument(Bind, TEXT("TintMesh"), UStaticMeshComponent::StaticClass());
    FEdGraphPinType InsetType;
    InsetType.PinCategory = UEdGraphSchema_K2::PC_Float;
    auto* Inset = Bind->CreateUserDefinedPin(TEXT("TopInset"), InsetType, EGPD_Output);
    FEdGraphPinType AmmoType;
    AmmoType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
    auto* StockAmmo = Bind->CreateUserDefinedPin(TEXT("StockAmmo"), AmmoType, EGPD_Output);
    auto* Ready = Branch(Graph, Pin(Bind, TEXT("then")), Math(Graph, TEXT("BooleanAND"), Valid(Graph, Parent), Valid(Graph, Surface)));
    auto* Bounds = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("GetComponentBounds"));
    Wire(Surface, Bounds, TEXT("Component"));
    auto* Origin = SplitPosition(Graph, Pin(Bounds, TEXT("Origin")));
    auto* Extent = SplitPosition(Graph, Pin(Bounds, TEXT("BoxExtent")));
    auto* Axis = SplitPosition(Graph, Out(Call(Graph, USceneComponent::StaticClass(), TEXT("K2_GetComponentLocation"), nullptr, Parent)));
    auto* Position = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeVector"));
    Wire(Pin(Axis, TEXT("X")), Position, TEXT("X"));
    Wire(Pin(Axis, TEXT("Y")), Position, TEXT("Y"));
    // Projector planes include transparent texels above the visible art.
    auto* Height = Pin(Extent, TEXT("Z"));
    auto* VisibleHeight = Math(Graph, TEXT("Subtract_FloatFloat"), Height, Math(Graph, TEXT("Multiply_FloatFloat"), Height, Inset));
    auto* Top = Math(Graph, TEXT("Add_FloatFloat"), Pin(Origin, TEXT("Z")), VisibleHeight);
    Wire(Math(Graph, TEXT("Add_FloatFloat"), Top, nullptr, ProjectionGap), Position, TEXT("Z"));

    // The stock mesh is a plane with local +Z as its normal. Fuel uses a widget facing local +X.
    auto* Facing = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeRotFromXZ"));
    Wire(Out(Call(Graph, USceneComponent::StaticClass(), TEXT("GetUpVector"), nullptr, Surface)), Facing, TEXT("X"));
    Wire(Out(Call(Graph, USceneComponent::StaticClass(), TEXT("GetUpVector"), nullptr, Parent)), Facing, TEXT("Z"));
    auto* Rotation = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectRotator"));
    Wire(Out(Facing), Rotation, TEXT("A"));
    Wire(Out(Call(Graph, USceneComponent::StaticClass(), TEXT("K2_GetComponentRotation"), nullptr, Surface)), Rotation, TEXT("B"));
    Wire(Valid(Graph, Mesh), Rotation, TEXT("bPickA"));
    auto* Move = Call(Graph, AActor::StaticClass(), TEXT("K2_SetActorLocationAndRotation"), Pin(Ready, TEXT("then")), Self);
    Wire(Out(Position), Move, TEXT("NewLocation"));
    Wire(Out(Rotation), Move, TEXT("NewRotation"));
    auto* MarkerRoot = Out(Call(Graph, AActor::StaticClass(), TEXT("K2_GetRootComponent"), nullptr, Self));
    auto* Attach = Call(Graph, USceneComponent::StaticClass(), TEXT("K2_AttachToComponent"), Pin(Move, TEXT("then")), MarkerRoot);
    Wire(Parent, Attach, TEXT("Parent"));
    for (const auto* Rule : { TEXT("LocationRule"), TEXT("RotationRule"), TEXT("ScaleRule") })
    {
        Pin(Attach, Rule)->DefaultValue = TEXT("KeepWorld");
    }
    Pin(Attach, TEXT("bWeldSimulatedBodies"))->DefaultValue = TEXT("false");
    auto* Bound = Set(Graph, Pin(Attach, TEXT("then")), TEXT("HasProjection"), Out(Attach));
    auto* UseMesh = Branch(Graph, Bound, Valid(Graph, Mesh));
    auto* MeshBound = Set(Graph, Pin(UseMesh, TEXT("then")), TEXT("SourceMesh"), Mesh);
    auto* NativeDigits = BindAmmoMaterial(Graph, MeshBound, Mesh);
    auto* UseAmmoBloom = Branch(Graph, NativeDigits, StockAmmo);
    EnableAmmoBloomWindow(Graph, Pin(UseAmmoBloom, TEXT("then")), BloomWindow);
    auto* Widget = CastTo(Graph, Surface, UWidgetComponent::StaticClass());
    auto* UseWidget = Branch(Graph, Pin(UseMesh, TEXT("else")), Valid(Graph, Widget));
    auto* BoundWidget = Set(Graph, Pin(UseWidget, TEXT("then")), TEXT("SourceWidget"), Widget);
    auto* AwaitColor = Call(Graph, AActor::StaticClass(), TEXT("SetActorHiddenInGame"), BoundWidget, Self);
    Pin(AwaitColor, TEXT("bNewHidden"))->DefaultValue = TEXT("true"); // Avoid a frame with the generic tint.
}

// Copy the fuel widget's text color multiplied by its user widget tint.
void UpdateWidgetTint(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* TextMID)
{
    auto* WidgetComponent = Read(Graph, TEXT("SourceWidget"));
    auto* HasComponent = Branch(Graph, Exec, Valid(Graph, WidgetComponent));
    auto* Widget = Out(Call(Graph, UWidgetComponent::StaticClass(), TEXT("GetUserWidgetObject"), nullptr, WidgetComponent));
    auto* FoundText = Pin(HasComponent, TEXT("then"));
    auto* Text = FuelWidgetText(Graph, FoundText, Widget);
    auto* Color = Node<UK2Node_BreakStruct>(Graph);
    Color->StructType = FSlateColor::StaticStruct();
    Color->bMadeAfterOverridePinRemoval = true;
    Color->AllocateDefaultPins();
    Wire(Read(Graph, TEXT("ColorAndOpacity"), UTextBlock::StaticClass(), Text), Color, TEXT("SlateColor"));
    auto* Tint = Math(Graph, TEXT("Multiply_LinearColorLinearColor"), Pin(Color, TEXT("SpecifiedColor")),
        Read(Graph, TEXT("ColorAndOpacity"), UUserWidget::StaticClass(), Widget));
    auto* SetTint = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("SetVectorParameterValue"), FoundText, TextMID);
    Pin(SetTint, TEXT("ParameterName"))->DefaultValue = TEXT("Tint");
    Wire(Tint, SetTint, TEXT("Value"));
    auto* Show = Call(Graph, AActor::StaticClass(), TEXT("SetActorHiddenInGame"), Pin(SetTint, TEXT("then")));
    Pin(Show, TEXT("bNewHidden"))->DefaultValue = TEXT("false");
    UpdateFuelDigits(Graph, Pin(Show, TEXT("then")), WidgetComponent, Widget, Text);
}

// Read the source material, using a private MID to expose parameters inherited by constant instances.
void BuildTintUpdate(UEdGraph* Graph, UEdGraphPin* Start)
{
    auto* TextMID = Read(Graph, TEXT("TextMID"));
    auto* Mesh = Read(Graph, TEXT("SourceMesh"));
    auto* Ready = Branch(Graph, Start, Valid(Graph, TextMID));
    auto* FromMesh = Branch(Graph, Pin(Ready, TEXT("then")), Valid(Graph, Mesh));
    auto* Source = Out(Call(Graph, UPrimitiveComponent::StaticClass(), TEXT("GetMaterial"), nullptr, Mesh));
    auto* Update = Sequence(Graph, Pin(FromMesh, TEXT("then")));
    auto* Changed = Branch(Graph, Pin(Update, TEXT("then_0")),
        Math(Graph, TEXT("NotEqual_ObjectObject"), Source, Read(Graph, TEXT("LastStockMaterial"))));
    auto* Stored = Set(Graph, Pin(Changed, TEXT("then")), TEXT("LastStockMaterial"), Source);
    auto* StockMID = CastTo(Graph, Source, UMaterialInstanceDynamic::StaticClass());
    auto* AlreadyDynamic = Branch(Graph, Stored, Valid(Graph, StockMID));
    Set(Graph, Pin(AlreadyDynamic, TEXT("then")), TEXT("TintReader"), StockMID);
    auto* StaticMaterial = Branch(Graph, Pin(AlreadyDynamic, TEXT("else")), Valid(Graph, Source));
    auto* PrivateMID = Call(Graph, UKismetMaterialLibrary::StaticClass(), TEXT("CreateDynamicMaterialInstance"), Pin(StaticMaterial, TEXT("then")));
    Wire(Source, PrivateMID, TEXT("Parent"));
    Set(Graph, Pin(PrivateMID, TEXT("then")), TEXT("TintReader"), Out(PrivateMID));

    auto* Reader = Read(Graph, TEXT("TintReader"));
    auto* CanRead = Branch(Graph, Pin(Update, TEXT("then_1")), Valid(Graph, Reader));
    auto* ReadTint = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("K2_GetVectorParameterValue"), Pin(CanRead, TEXT("then")), Reader);
    Pin(ReadTint, TEXT("ParameterName"))->DefaultValue = TEXT("Tint");
    auto* Tint = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("SetVectorParameterValue"), Pin(ReadTint, TEXT("then")), TextMID);
    Pin(Tint, TEXT("ParameterName"))->DefaultValue = TEXT("Tint");
    Wire(Out(ReadTint), Tint, TEXT("Value"));
    auto* ReadGlow = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("K2_GetScalarParameterValue"), Pin(Tint, TEXT("then")), Reader);
    Pin(ReadGlow, TEXT("ParameterName"))->DefaultValue = TEXT("Glow");
    auto* GlowOrDefault = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectFloat"));
    Wire(Out(ReadGlow), GlowOrDefault, TEXT("A"));
    Pin(GlowOrDefault, TEXT("B"))->DefaultValue = FString::SanitizeFloat(DefaultMarkerGlow);
    Wire(Math(Graph, TEXT("Greater_FloatFloat"), Out(ReadGlow), nullptr, TEXT("0.0")), GlowOrDefault, TEXT("bPickA"));
    auto* Glow = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("SetScalarParameterValue"), Pin(ReadGlow, TEXT("then")), TextMID);
    Pin(Glow, TEXT("ParameterName"))->DefaultValue = TEXT("Glow");
    Wire(Out(GlowOrDefault), Glow, TEXT("Value"));
    auto* Show = Call(Graph, AActor::StaticClass(), TEXT("SetActorHiddenInGame"), Pin(Glow, TEXT("then")));
    Pin(Show, TEXT("bNewHidden"))->DefaultValue = TEXT("false");
    UpdateAmmoMaterial(Graph, Pin(Show, TEXT("then")), Reader, Out(ReadTint), Out(ReadGlow));

    UpdateWidgetTint(Graph, Pin(FromMesh, TEXT("else")), TextMID);
}

// Generate the local marker actor, its stock binding event, and the frame-by-frame tint copy.
UBlueprint* GenerateMarker(UMaterial* Material)
{
    auto* Blueprint = Make(AActor::StaticClass(), FString(Mount) + HologramMarker, HologramMarker);
    auto* SCS = Blueprint->SimpleConstructionScript;
    auto* Root = SCS->CreateNode(USceneComponent::StaticClass(), TEXT("ProjectionOrigin"));
    SCS->AddNode(Root);
    AddDigitFace(SCS, Root, Material, TEXT("FrontDigits"), 0.0f);
    AddDigitFace(SCS, Root, Material, TEXT("RearDigits"), 180.0f);
    AddAmmoFace(SCS, Root);
    AddFuelDigitWidget(SCS, Root);
    AddPumpDigitMesh(SCS, Root);
    auto* BloomWindow = MakeAmmoBloomWindow();
    AddAmmoBloomWindow(SCS, Root);
    Member(Blueprint, TEXT("HasProjection"), UEdGraphSchema_K2::PC_Boolean);
    Member(Blueprint, TEXT("TextMID"), UEdGraphSchema_K2::PC_Object, UMaterialInstanceDynamic::StaticClass());
    Member(Blueprint, TEXT("TintReader"), UEdGraphSchema_K2::PC_Object, UMaterialInstanceDynamic::StaticClass());
    Member(Blueprint, TEXT("LastStockMaterial"), UEdGraphSchema_K2::PC_Object, UMaterialInterface::StaticClass());
    Member(Blueprint, TEXT("SourceMesh"), UEdGraphSchema_K2::PC_Object, UStaticMeshComponent::StaticClass());
    Member(Blueprint, TEXT("SourceWidget"), UEdGraphSchema_K2::PC_Object, UWidgetComponent::StaticClass());
    Member(Blueprint, TEXT("FuelDigitText"), UEdGraphSchema_K2::PC_Object, UTextBlock::StaticClass());
    Member(Blueprint, TEXT("LastPumpLabel"), UEdGraphSchema_K2::PC_String);
    Member(Blueprint, TEXT("AmmoMID"), UEdGraphSchema_K2::PC_Object, UMaterialInstanceDynamic::StaticClass());
    Member(Blueprint, TEXT("AmmoBloomMID"), UEdGraphSchema_K2::PC_Object, UMaterialInstanceDynamic::StaticClass());
    Member(Blueprint, TEXT("AmmoMask"), UEdGraphSchema_K2::PC_Object, UTextureRenderTarget2D::StaticClass());
    Member(Blueprint, TEXT("LastAmmoNumber"), UEdGraphSchema_K2::PC_String);
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);

    auto* Graph = Blueprint->UbergraphPages[0];
    auto* Self = Node<UK2Node_Self>(Graph);
    Self->AllocateDefaultPins();
    auto* Start = Node<UK2Node_Event>(Graph);
    Start->EventReference.SetExternalMember(TEXT("ReceiveBeginPlay"), AActor::StaticClass());
    Start->bOverrideFunction = true;
    Start->AllocateDefaultPins();
    auto* MID = Call(Graph, UKismetMaterialLibrary::StaticClass(), TEXT("CreateDynamicMaterialInstance"), Pin(Start, TEXT("then")));
    GetDefault<UEdGraphSchema_K2>()->TrySetDefaultObject(*Pin(MID, TEXT("Parent")), Material);
    auto* SetMID = Set(Graph, Pin(MID, TEXT("then")), TEXT("TextMID"), Out(MID));
    auto* Front = Call(Graph, UTextRenderComponent::StaticClass(), TEXT("SetTextMaterial"), SetMID, Read(Graph, TEXT("FrontDigits")));
    Wire(Out(MID), Front, TEXT("Material"));
    auto* Rear = Call(Graph, UTextRenderComponent::StaticClass(), TEXT("SetTextMaterial"), Pin(Front, TEXT("then")), Read(Graph, TEXT("RearDigits")));
    Wire(Out(MID), Rear, TEXT("Material"));

    auto* Tick = Node<UK2Node_Event>(Graph);
    Tick->EventReference.SetExternalMember(TEXT("ReceiveTick"), AActor::StaticClass());
    Tick->bOverrideFunction = true;
    Tick->AllocateDefaultPins();
    auto* Update = Sequence(Graph, Pin(Tick, TEXT("then")));
    BuildTintUpdate(Graph, Pin(Update, TEXT("then_0")));
    TickAmmoFace(Graph, Pin(Update, TEXT("then_1")));
    BuildProjectionBinding(Graph, Pin(Self, TEXT("self")), BloomWindow);
    Save(Blueprint);
    return Blueprint;
}

// Select the stock beacon subclass prefix for a specifically routed pod.
UEdGraphPin* ExpectedBeacon(UEdGraph* Graph, UEdGraphPin* PodName)
{
    auto* Prefix = Out(Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("MakeLiteralString")));
    for (const auto& Route : AdditionalRoutes)
    {
        auto* Matches = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("StartsWith"));
        Wire(PodName, Matches, TEXT("SourceString"));
        Pin(Matches, TEXT("InPrefix"))->DefaultValue = Route.Pod;
        auto* Select = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectString"));
        Wire(Out(Matches), Select, TEXT("bPickA"));
        Pin(Select, TEXT("A"))->DefaultValue = Route.Beacon;
        Wire(Prefix, Select, TEXT("B"));
        Prefix = Out(Select);
    }
    return Prefix;
}

// Look for the nearest beacon of the matching family and optional subclass within the target radius.
void FindBeacon(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Target, UClass* Family, UEdGraphPin* Prefix = nullptr)
{
    auto* Loop = Actors(Graph, Exec, Family);
    auto* Beacon = Pin(Loop, TEXT("Array Element"));
    auto* Location = Out(Call(Graph, AActor::StaticClass(), TEXT("K2_GetActorLocation"), nullptr, Beacon));
    auto* Distance = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("Vector_DistanceSquared"));
    Wire(Target, Distance, TEXT("V1"));
    Wire(Location, Distance, TEXT("V2"));
    auto* Candidate = Pin(Loop, TEXT("LoopBody"));
    if (Prefix)
    {
        auto* Matches = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("StartsWith"));
        Wire(Name(Graph, Beacon), Matches, TEXT("SourceString"));
        Wire(Prefix, Matches, TEXT("InPrefix"));
        auto* Length = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("Len"));
        Wire(Prefix, Length, TEXT("S"));
        auto* Unrestricted = Math(Graph, TEXT("EqualEqual_IntInt"), Out(Length), nullptr, TEXT("0"));
        Candidate = Pin(Branch(Graph, Candidate, Math(Graph, TEXT("BooleanOR"), Unrestricted, Out(Matches))), TEXT("then"));
    }
    auto* Closer = Branch(Graph, Candidate, Math(Graph, TEXT("Less_FloatFloat"), Out(Distance), Read(Graph, TEXT("NearestBeaconDistSquared"))));
    auto* Radius = Set(Graph, Pin(Closer, TEXT("then")), TEXT("NearestBeaconDistSquared"), Out(Distance));
    Set(Graph, Radius, TEXT("NearestBeacon"), Beacon);
}

// Hand the stock rotor and visible surface to the marker, preserving the exact runtime hierarchy.
void BindBeacon(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* MarkerActor, UEdGraphPin* Beacon,
    UClass* BeaconClass, UClass* MarkerClass, bool bFuel, UEdGraphPin* StockAmmo = nullptr)
{
    auto* Stock = CastTo(Graph, Beacon, BeaconClass);
    auto* Surface = Read(Graph, bFuel ? TEXT("Widget") : TEXT("Mesh_Hologram1"), BeaconClass, Stock);
    auto* Bind = Call(Graph, MarkerClass, TEXT("BindProjection"), Exec, MarkerActor);
    Wire(Read(Graph, bFuel ? TEXT("Hologram") : TEXT("RotatingScene"), BeaconClass, Stock), Bind, TEXT("Rotor"));
    Wire(Surface, Bind, TEXT("Surface"));
    if (StockAmmo) { Wire(StockAmmo, Bind, TEXT("StockAmmo")); }
    if (!bFuel)
    {
        Wire(Surface, Bind, TEXT("TintMesh"));
        auto* StockBeaconName = Name(Graph, Beacon);
        auto* IsTether = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("StartsWith"));
        Wire(StockBeaconName, IsTether, TEXT("SourceString"));
        Pin(IsTether, TEXT("InPrefix"))->DefaultValue = TEXT("BP_TetherDispenserBeacon_C");
        auto* IsBarrel = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("StartsWith"));
        Wire(StockBeaconName, IsBarrel, TEXT("SourceString"));
        Pin(IsBarrel, TEXT("InPrefix"))->DefaultValue = TEXT("BP_BarrelDispenserBeacon_C");
        auto* Inset = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectFloat"));
        Pin(Inset, TEXT("A"))->DefaultValue = TallMeshTopInset;
        Pin(Inset, TEXT("B"))->DefaultValue = MeshTopInset;
        Wire(Math(Graph, TEXT("BooleanOR"), Out(IsTether), Out(IsBarrel)), Inset, TEXT("bPickA"));
        Wire(Out(Inset), Bind, TEXT("TopInset"));
    }
}

// Render the numeric countdown and look for a stock projector until it is bound.
void Draw(const FProbe& Probe, UEdGraphPin* Exec, UEdGraphPin* Pod, UEdGraphPin* Target, UEdGraphPin* Label,
    const FHologramClasses& Visuals)
{
    auto* Graph = Probe.Graph;
    auto* PodName = Name(Graph, Pod);
    auto* RequiredPrefix = ExpectedBeacon(Graph, PodName);
    auto* Run = Sequence(Graph, Exec);
    auto* Existing = Branch(Graph, Pin(Run, TEXT("then_0")), Valid(Graph, Marker(Graph, Pod)));
    auto* Transform = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeTransform"));
    Wire(Math(Graph, TEXT("Add_VectorVector"), Target, nullptr, UnboundHeight), Transform, TEXT("Location"));
    auto* Spawn = Node<UK2Node_SpawnActorFromClass>(Graph);
    Spawn->AllocateDefaultPins();
    ClassPin(Spawn, TEXT("Class"), Visuals.Marker);
    Pin(Spawn, TEXT("CollisionHandlingOverride"))->DefaultValue = TEXT("AlwaysSpawn");
    Wire(Out(Transform), Spawn, TEXT("SpawnTransform"));
    Wire(Pin(Existing, TEXT("else")), Spawn, TEXT("execute"));
    // A specialized marker can arrive before its beacon. Wait to display it in the correct color and phase.
    auto* PrefixLength = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("Len"));
    Wire(RequiredPrefix, PrefixLength, TEXT("S"));
    auto* Visibility = Call(Graph, AActor::StaticClass(), TEXT("SetActorHiddenInGame"), Pin(Spawn, TEXT("then")), Out(Spawn));
    Wire(Math(Graph, TEXT("Greater_IntInt"), Out(PrefixLength), nullptr, TEXT("0")), Visibility, TEXT("bNewHidden"));
    EditMarker(Graph, Pin(Visibility, TEXT("then")), Pod, Out(Spawn));

    auto* Actor = CastTo(Graph, Marker(Graph, Pod), Visuals.Marker);
    auto* Ready = Branch(Graph, Pin(Run, TEXT("then_1")), Valid(Graph, Actor));
    auto* InText = Call(Graph, UKismetTextLibrary::StaticClass(), TEXT("Conv_StringToText"));
    Wire(Label, InText, TEXT("InString"));
    auto* Front = Read(Graph, TEXT("FrontDigits"), Visuals.Marker, Actor);
    auto* Rear = Read(Graph, TEXT("RearDigits"), Visuals.Marker, Actor);
    auto* FrontLabel = Call(Graph, UTextRenderComponent::StaticClass(), TEXT("K2_SetText"), Pin(Ready, TEXT("then")), Front);
    Wire(Out(InText), FrontLabel, TEXT("Value"));
    auto* RearLabel = Call(Graph, UTextRenderComponent::StaticClass(), TEXT("K2_SetText"), Pin(FrontLabel, TEXT("then")), Rear);
    Wire(Out(InText), RearLabel, TEXT("Value"));
    auto* Expire = Call(Graph, AActor::StaticClass(), TEXT("SetLifeSpan"), Pin(RearLabel, TEXT("then")), Actor);
    Pin(Expire, TEXT("InLifespan"))->DefaultValue = TEXT("0.6"); // Retire the marker if the pod stops being sampled.
    auto* Work = Sequence(Graph, Pin(Expire, TEXT("then")));
    auto* IsPump = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("StartsWith"));
    Wire(PodName, IsPump, TEXT("SourceString"));
    Pin(IsPump, TEXT("InPrefix"))->DefaultValue = TEXT("BP_Refinery_Extractor_C");
    auto* Appearance = Sequence(Graph, Pin(Work, TEXT("then_0")));
    auto* PumpDigits = Branch(Graph, Pin(Appearance, TEXT("then_0")), Out(IsPump));
    DrawPumpDigits(Graph, Pin(PumpDigits, TEXT("then")), Actor, Visuals.Marker, Label);
    auto* Bound = Branch(Graph, Pin(Appearance, TEXT("then_1")), Read(Graph, TEXT("HasProjection"), Visuals.Marker, Actor));

    auto* Reset = Variable<UK2Node_VariableSet>(Graph, TEXT("NearestBeacon"), nullptr, nullptr);
    Wire(Pin(Bound, TEXT("else")), Reset, TEXT("execute"));
    auto* Radius = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("MakeLiteralFloat"));
    Pin(Radius, TEXT("Value"))->DefaultValue = BeaconMatchRadiusSquared;
    auto* Select = Sequence(Graph, Set(Graph, Pin(Reset, TEXT("then")), TEXT("NearestBeaconDistSquared"), Out(Radius)));
    auto* IsFuel = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("StartsWith"));
    Wire(PodName, IsFuel, TEXT("SourceString"));
    Pin(IsFuel, TEXT("InPrefix"))->DefaultValue = TEXT("BP_Salvage_FuelPod");
    auto* Family = Branch(Graph, Pin(Select, TEXT("then_0")), Out(IsFuel));
    FindBeacon(Graph, Pin(Family, TEXT("then")), Target, Visuals.FuelBeacon);
    auto* Pump = Branch(Graph, Pin(Family, TEXT("else")), Out(IsPump));
    FindBeacon(Graph, Pin(Pump, TEXT("then")), Target, Visuals.PumpPlacement);
    FindBeacon(Graph, Pin(Pump, TEXT("else")), Target, Visuals.SupplyBeacon, RequiredPrefix);
    auto* Beacon = Read(Graph, TEXT("NearestBeacon"));
    auto* Found = Branch(Graph, Pin(Select, TEXT("then_1")), Valid(Graph, Beacon));
    auto* UsePlacement = Branch(Graph, Pin(Found, TEXT("then")), Out(IsPump));
    BindPumpPlacement(Graph, Pin(UsePlacement, TEXT("then")), Actor, Visuals.Marker, Beacon, Target);
    auto* Which = Branch(Graph, Pin(UsePlacement, TEXT("else")), Out(IsFuel));
    auto* IsAmmo = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("StartsWith"));
    Wire(PodName, IsAmmo, TEXT("SourceString"));
    Pin(IsAmmo, TEXT("InPrefix"))->DefaultValue = TEXT("BP_SupplyPod_Ammo_C");
    BindBeacon(Graph, Pin(Which, TEXT("then")), Actor, Beacon, Visuals.FuelBeacon, Visuals.Marker, true);
    BindBeacon(Graph, Pin(Which, TEXT("else")), Actor, Beacon, Visuals.SupplyBeacon, Visuals.Marker, false, Out(IsAmmo));

    auto* Printed = Call(Graph, UKismetTextLibrary::StaticClass(), TEXT("Conv_TextToString"));
    Wire(Read(Graph, TEXT("Text"), UTextRenderComponent::StaticClass(), Front), Printed, TEXT("InText"));
    auto* Location = Out(Call(Graph, AActor::StaticClass(), TEXT("K2_GetActorLocation"), nullptr, Actor));
    auto* IsAttached = Convert(Graph, TEXT("Conv_BoolToString"), TEXT("InBool"), Read(Graph, TEXT("HasProjection"), Visuals.Marker, Actor));
    auto* MaskLength = Convert(Graph, TEXT("Len"), TEXT("S"), Read(Graph, TEXT("LastAmmoNumber"), Visuals.Marker, Actor));
    auto* StockMask = Convert(Graph, TEXT("Conv_BoolToString"), TEXT("InBool"), Math(Graph, TEXT("Greater_IntInt"), MaskLength, nullptr, TEXT("0")));
    Record(Probe, Pin(Work, TEXT("then_1")), TEXT("MARKER|"), { Name(Graph, Pod), Position(Graph, Location), Out(Printed), IsAttached, StockMask });
}
