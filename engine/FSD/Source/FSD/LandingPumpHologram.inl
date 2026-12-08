// Use the refinery's three-dimensional placement material on solid numeral strokes.

constexpr TCHAR PumpMaterialPackage[] = TEXT("/Game/WeaponsNTools/SupplyPod/Assets/M_BlueprintMaterial"); // Stock refinery ghost material.
constexpr TCHAR PumpMaterialName[] = TEXT("M_BlueprintMaterial"); // Stock export name for the editor declaration.
constexpr float PumpDigitSpacing = 36.0f; // Center-to-center advance in world centimeters.
constexpr float PumpStrokeDepth = 0.035f; // Cube mesh depth as a fraction of the engine's 100 cm cube.
constexpr int32 PumpDigitSegments[] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F }; // Lit segments for digits 0–9.

struct FPumpStroke
{
    float Y, Z, Width, Height;
};
// Positions and sizes in centimeters as read by the viewer, clockwise from the top.
constexpr FPumpStroke PumpStrokes[] = {
    { 0, 55, 24, 6 }, { 13, 43, 6, 18 }, { 13, 18, 6, 18 },
    { 0, 6, 24, 6 }, { -13, 18, 6, 18 }, { -13, 43, 6, 18 }, { 0, 30.5f, 24, 6 },
};

// Bind the original material path at runtime without shipping a replacement for it.
void AddPumpDigitMesh(USimpleConstructionScript* SCS, USCS_Node* Root)
{
    auto* Package = CreatePackage(PumpMaterialPackage);
    auto* Material = FindObject<UMaterial>(Package, PumpMaterialName);
    if (!Material)
    {
        Material = NewObject<UMaterial>(Package, PumpMaterialName, RF_Public | RF_Standalone);
        SaveAsset(Material);
    }
    auto* Node = SCS->CreateNode(UInstancedStaticMeshComponent::StaticClass(), TEXT("PumpDigitMesh"));
    auto* Mesh = CastChecked<UInstancedStaticMeshComponent>(Node->ComponentTemplate);
    Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
    Mesh->SetMaterial(0, Material);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetCastShadow(false);
    Root->AddChildNode(Node);
}

// Face the digits toward the viewer while the refinery placement keeps its stock orientation.
void FacePumpDigits(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Mesh)
{
    auto* Camera = Out(Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetPlayerCameraManager")));
    auto* Ready = Branch(Graph, Exec, Valid(Graph, Camera));
    auto* Look = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("FindLookAtRotation"));
    Wire(Out(Call(Graph, USceneComponent::StaticClass(), TEXT("K2_GetComponentLocation"), nullptr, Mesh)), Look, TEXT("Start"));
    Wire(Out(Call(Graph, APlayerCameraManager::StaticClass(), TEXT("GetCameraLocation"), nullptr, Camera)), Look, TEXT("Target"));
    auto* Angles = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakRotator"));
    Wire(Out(Look), Angles, TEXT("InRot"));
    auto* Turn = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeRotator"));
    Wire(Pin(Angles, TEXT("Yaw")), Turn, TEXT("Yaw"));
    auto* Rotate = Call(Graph, USceneComponent::StaticClass(), TEXT("K2_SetWorldRotation"), Pin(Ready, TEXT("then")), Mesh);
    Wire(Out(Turn), Rotate, TEXT("NewRotation"));
}

// Rebuild the active mesh strokes only when the numeric label changes.
void DrawPumpDigits(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Actor, UClass* Marker, UEdGraphPin* Label)
{
    auto* Mesh = Read(Graph, TEXT("PumpDigitMesh"), Marker, Actor);
    auto* Update = Sequence(Graph, Exec);
    FacePumpDigits(Graph, Pin(Update, TEXT("then_0")), Mesh);
    auto* Changed = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("NotEqual_StrStr"));
    Wire(Label, Changed, TEXT("A"));
    Wire(Read(Graph, TEXT("LastPumpLabel"), Marker, Actor), Changed, TEXT("B"));
    auto* Refresh = Branch(Graph, Pin(Update, TEXT("then_1")), Out(Changed));
    auto* Front = Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Pin(Refresh, TEXT("then")),
        Read(Graph, TEXT("FrontDigits"), Marker, Actor));
    auto* Rear = Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Pin(Front, TEXT("then")),
        Read(Graph, TEXT("RearDigits"), Marker, Actor));
    auto* Clear = Call(Graph, UInstancedStaticMeshComponent::StaticClass(), TEXT("ClearInstances"), Pin(Rear, TEXT("then")), Mesh);
    auto* Characters = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("GetCharacterArrayFromString"));
    Wire(Label, Characters, TEXT("SourceString"));
    auto* Digits = ForEach(Graph, Pin(Clear, TEXT("then")), Out(Characters));
    auto* Digit = Convert(Graph, TEXT("Conv_StringToInt"), TEXT("InString"), Pin(Digits, TEXT("Array Element")));
    auto* Zero = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("MakeLiteralInt"));
    auto* Bits = Out(Zero);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(PumpDigitSegments); ++Index)
    {
        auto* Select = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectInt"));
        Pin(Select, TEXT("A"))->DefaultValue = FString::FromInt(PumpDigitSegments[Index]);
        Wire(Bits, Select, TEXT("B"));
        Wire(Math(Graph, TEXT("EqualEqual_IntInt"), Digit, nullptr, *FString::FromInt(Index)), Select, TEXT("bPickA"));
        Bits = Out(Select);
    }
    auto* Length = Convert(Graph, TEXT("Len"), TEXT("S"), Label);
    auto ToFloat = [&](UEdGraphPin* Value)
    {
        auto* ConvertInt = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("Conv_IntToFloat"));
        Wire(Value, ConvertInt, TEXT("InInt"));
        return Out(ConvertInt);
    };
    auto* Mid = Math(Graph, TEXT("Multiply_FloatFloat"),
        ToFloat(Math(Graph, TEXT("Subtract_IntInt"), Length, nullptr, TEXT("1"))), nullptr, TEXT("0.5"));
    auto* Offset = Math(Graph, TEXT("Multiply_FloatFloat"),
        Math(Graph, TEXT("Subtract_FloatFloat"), Mid, ToFloat(Pin(Digits, TEXT("Array Index")))),
        nullptr, *FString::SanitizeFloat(PumpDigitSpacing));
    auto* Next = Pin(Digits, TEXT("LoopBody"));
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(PumpStrokes); ++Index)
    {
        const auto& Stroke = PumpStrokes[Index];
        auto* Segment = Math(Graph, TEXT("And_IntInt"), Bits, nullptr, *FString::FromInt(1 << Index));
        auto* Route = Sequence(Graph, Next);
        auto* Lit = Branch(Graph, Pin(Route, TEXT("then_0")), Math(Graph, TEXT("NotEqual_IntInt"), Segment, nullptr, TEXT("0")));
        auto* Position = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeVector"));
        // The camera sees the horizontal axis opposite to the component's local Y.
        Wire(Math(Graph, TEXT("Subtract_FloatFloat"), Offset, nullptr, *FString::SanitizeFloat(Stroke.Y)), Position, TEXT("Y"));
        Pin(Position, TEXT("Z"))->DefaultValue = FString::SanitizeFloat(Stroke.Z);
        auto* Transform = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeTransform"));
        Wire(Out(Position), Transform, TEXT("Location"));
        Pin(Transform, TEXT("Scale"))->DefaultValue = FString::Printf(TEXT("%f,%f,%f"),
            PumpStrokeDepth, Stroke.Width / 100.0f, Stroke.Height / 100.0f);
        auto* Add = Call(Graph, UInstancedStaticMeshComponent::StaticClass(), TEXT("AddInstance"), Pin(Lit, TEXT("then")), Mesh);
        Wire(Out(Transform), Add, TEXT("InstanceTransform"));
        Next = Pin(Route, TEXT("then_1"));
    }
    Set(Graph, Pin(Digits, TEXT("Completed")), TEXT("LastPumpLabel"), Label, Marker, Actor);
}

// Place the numeral above the actual refinery hologram and retain its live stock material.
void BindPumpPlacement(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Marker, UClass* MarkerClass,
    UEdGraphPin* Placement, UEdGraphPin* Target)
{
    auto* Bounds = Call(Graph, AActor::StaticClass(), TEXT("GetActorBounds"), nullptr, Placement);
    auto* Origin = SplitPosition(Graph, Pin(Bounds, TEXT("Origin")));
    auto* Extent = SplitPosition(Graph, Pin(Bounds, TEXT("BoxExtent")));
    auto* Location = SplitPosition(Graph, Target);
    auto* Above = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeVector"));
    Wire(Pin(Location, TEXT("X")), Above, TEXT("X"));
    Wire(Pin(Location, TEXT("Y")), Above, TEXT("Y"));
    auto* Top = Math(Graph, TEXT("Add_FloatFloat"), Pin(Origin, TEXT("Z")), Pin(Extent, TEXT("Z")));
    Wire(Math(Graph, TEXT("Add_FloatFloat"), Top, nullptr, ProjectionGap), Above, TEXT("Z"));
    auto* Move = Call(Graph, AActor::StaticClass(), TEXT("K2_SetActorLocation"), Exec, Marker);
    Wire(Out(Above), Move, TEXT("NewLocation"));
    auto* Bound = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("MakeLiteralBool"));
    Pin(Bound, TEXT("Value"))->DefaultValue = TEXT("true");
    auto* Saved = Set(Graph, Pin(Move, TEXT("then")), TEXT("HasProjection"), Out(Bound), MarkerClass, Marker);

    auto* Find = Call(Graph, AActor::StaticClass(), TEXT("GetComponentByClass"), nullptr, Placement);
    ClassPin(Find, TEXT("ComponentClass"), USkeletalMeshComponent::StaticClass());
    auto* Source = CastTo(Graph, Out(Find), USkeletalMeshComponent::StaticClass());
    auto* HasSource = Branch(Graph, Saved, Valid(Graph, Source));
    auto* Material = Out(Call(Graph, UPrimitiveComponent::StaticClass(), TEXT("GetMaterial"), nullptr, Source));
    auto* HasMaterial = Branch(Graph, Pin(HasSource, TEXT("then")), Valid(Graph, Material));
    auto* Mesh = Read(Graph, TEXT("PumpDigitMesh"), MarkerClass, Marker);
    auto* Apply = Call(Graph, UPrimitiveComponent::StaticClass(), TEXT("SetMaterial"), Pin(HasMaterial, TEXT("then")), Mesh);
    Wire(Material, Apply, TEXT("Material"));
}
