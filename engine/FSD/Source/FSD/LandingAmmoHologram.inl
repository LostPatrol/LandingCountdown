// Render mesh beacon countdowns through their stock material with a local glyph mask.

constexpr int32 AmmoMaskResolution = 256; // Square canvas used by the stock material's Texture input.
constexpr float AmmoCardWidth = 150.0f; // World width and height of a stock hologram plane, in cm.
constexpr float AmmoCardCenterHeight = 28.8f; // Align the visible Canvas glyphs to the existing digit baseline.
constexpr float AmmoCanvasSizeCorrection = 1.14f; // Match the visible TextRender glyph height in the Canvas renderer.
const FRotator AmmoFaceFront(0.0f, -90.0f, 90.0f); // Point the stock plane's local normal along the marker's forward axis.
const FRotator AmmoFaceRear(0.0f, 90.0f, 90.0f); // Keep the texture upright when viewed from behind.

// Add the same stock plane mesh used by the beacon. The normal follows the marker's rotor.
void AddAmmoFace(USimpleConstructionScript* SCS, USCS_Node* Root)
{
    auto* Node = SCS->CreateNode(UStaticMeshComponent::StaticClass(), TEXT("AmmoFace"));
    auto* Face = CastChecked<UStaticMeshComponent>(Node->ComponentTemplate);
    Face->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")));
    check(Face->GetStaticMesh());
    const FVector2D MeshSize(Face->GetStaticMesh()->GetBounds().BoxExtent * 2.0f);
    Face->SetRelativeScale3D(FVector(AmmoCardWidth / MeshSize.X, AmmoCardWidth / MeshSize.Y, 1.0f));
    Face->SetRelativeLocation(FVector(0.0f, 0.0f, AmmoCardCenterHeight));
    Face->SetRelativeRotation(AmmoFaceFront);
    Face->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Face->SetCastShadow(false);
    Face->SetVisibility(false);
    Root->AddChildNode(Node);
}

// Create a separate material instance so masking the digits cannot change the stock beacon.
UEdGraphPin* BindAmmoMaterial(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Mesh)
{
    auto* Source = Out(Call(Graph, UPrimitiveComponent::StaticClass(), TEXT("GetMaterial"), nullptr, Mesh));
    auto* Instance = CastTo(Graph, Source, UMaterialInstance::StaticClass());
    auto* HasInstance = Branch(Graph, Exec, Valid(Graph, Instance));
    auto* Dynamic = CastTo(Graph, Source, UMaterialInstanceDynamic::StaticClass());
    // A material instance can inherit a constant instance, but an MID cannot parent another MID.
    auto* Select = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectObject"));
    Wire(Read(Graph, TEXT("Parent"), UMaterialInstance::StaticClass(), Instance), Select, TEXT("A"));
    Wire(Instance, Select, TEXT("B"));
    Wire(Valid(Graph, Dynamic), Select, TEXT("bSelectA"));
    auto* Parent = CastTo(Graph, Out(Select), UMaterialInterface::StaticClass());
    auto* Found = Branch(Graph, Pin(HasInstance, TEXT("then")), Valid(Graph, Parent));
    auto* MakeMID = Call(Graph, UKismetMaterialLibrary::StaticClass(), TEXT("CreateDynamicMaterialInstance"), Pin(Found, TEXT("then")));
    Wire(Parent, MakeMID, TEXT("Parent"));
    auto* CanRead = Branch(Graph, Pin(MakeMID, TEXT("then")), Valid(Graph, Out(MakeMID)));
    auto* Pattern = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("K2_GetTextureParameterValue"), Pin(CanRead, TEXT("then")), Out(MakeMID));
    Pin(Pattern, TEXT("ParameterName"))->DefaultValue = TEXT("Texture");
    auto* HasPattern = Branch(Graph, Pin(Pattern, TEXT("then")), Valid(Graph, Out(Pattern)));
    auto* MakeMask = Call(Graph, UKismetRenderingLibrary::StaticClass(), TEXT("CreateRenderTarget2D"), Pin(HasPattern, TEXT("then")));
    Pin(MakeMask, TEXT("Width"))->DefaultValue = FString::FromInt(AmmoMaskResolution);
    Pin(MakeMask, TEXT("Height"))->DefaultValue = FString::FromInt(AmmoMaskResolution);
    Pin(MakeMask, TEXT("Format"))->DefaultValue = TEXT("RTF_RGBA8");
    auto* Ready = Branch(Graph, Pin(MakeMask, TEXT("then")),
        Math(Graph, TEXT("BooleanAND"), Valid(Graph, Out(MakeMID)), Valid(Graph, Out(MakeMask))));
    auto* SetMask = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("SetTextureParameterValue"), Pin(Ready, TEXT("then")), Out(MakeMID));
    Pin(SetMask, TEXT("ParameterName"))->DefaultValue = TEXT("Texture");
    Wire(Out(MakeMask), SetMask, TEXT("Value"));
    // The stock shader also shows its secondary graphic at part of the rotation.
    auto* SetAlternateMask = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("SetTextureParameterValue"), Pin(SetMask, TEXT("then")), Out(MakeMID));
    Pin(SetAlternateMask, TEXT("ParameterName"))->DefaultValue = TEXT("Texture2");
    Wire(Out(MakeMask), SetAlternateMask, TEXT("Value"));
    auto* Material = Call(Graph, UPrimitiveComponent::StaticClass(), TEXT("SetMaterial"), Pin(SetAlternateMask, TEXT("then")), Read(Graph, TEXT("AmmoFace")));
    Wire(Out(MakeMID), Material, TEXT("Material"));
    auto* SavedMask = Set(Graph, Pin(Material, TEXT("then")), TEXT("AmmoMask"), Out(MakeMask));
    return Set(Graph, SavedMask, TEXT("AmmoMID"), Out(MakeMID));
}

// Flip a digit surface edge-on to keep the numerals legible on both halves of a turn.
void FaceStockCamera(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Face, const FRotator& Front, const FRotator& Rear)
{
    auto* Camera = Out(Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetPlayerCameraManager")));
    auto* HasCamera = Branch(Graph, Exec, Valid(Graph, Camera));
    auto* Position = Out(Call(Graph, AActor::StaticClass(), TEXT("K2_GetActorLocation")));
    auto* CameraPosition = Out(Call(Graph, APlayerCameraManager::StaticClass(), TEXT("GetCameraLocation"), nullptr, Camera));
    auto* Forward = Out(Call(Graph, AActor::StaticClass(), TEXT("GetActorForwardVector")));
    auto* TowardCamera = Math(Graph, TEXT("Subtract_VectorVector"), CameraPosition, Position);
    auto* Side = Math(Graph, TEXT("Dot_VectorVector"), TowardCamera, Forward);
    auto* Rotation = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectRotator"));
    Pin(Rotation, TEXT("A"))->DefaultValue = FString::Printf(TEXT("%f,%f,%f"), Front.Pitch, Front.Yaw, Front.Roll);
    Pin(Rotation, TEXT("B"))->DefaultValue = FString::Printf(TEXT("%f,%f,%f"), Rear.Pitch, Rear.Yaw, Rear.Roll);
    Wire(Math(Graph, TEXT("GreaterEqual_FloatFloat"), Side, nullptr, TEXT("0.0")), Rotation, TEXT("bPickA"));
    auto* Turn = Call(Graph, USceneComponent::StaticClass(), TEXT("K2_SetRelativeRotation"), Pin(HasCamera, TEXT("then")), Face);
    Wire(Out(Rotation), Turn, TEXT("NewRotation"));
}

// Draw the existing numeric label into a black-and-white mask only when it changes.
void DrawAmmoMask(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Face)
{
    auto* Front = Read(Graph, TEXT("FrontDigits"));
    auto* Text = Read(Graph, TEXT("Text"), UTextRenderComponent::StaticClass(), Front);
    auto* ToString = Call(Graph, UKismetTextLibrary::StaticClass(), TEXT("Conv_TextToString"));
    Wire(Text, ToString, TEXT("InText"));
    auto* Number = Out(ToString);
    auto* Changed = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("NotEqual_StrStr"));
    Wire(Number, Changed, TEXT("A"));
    Wire(Read(Graph, TEXT("LastAmmoNumber")), Changed, TEXT("B"));
    auto* HasNumber = Math(Graph, TEXT("Greater_IntInt"), Convert(Graph, TEXT("Len"), TEXT("S"), Number), nullptr, TEXT("0"));
    auto* NewNumber = Branch(Graph, Exec, Math(Graph, TEXT("BooleanAND"), HasNumber, Out(Changed)));
    auto* Mask = Read(Graph, TEXT("AmmoMask"));
    auto* Clear = Call(Graph, UKismetRenderingLibrary::StaticClass(), TEXT("ClearRenderTarget2D"), Pin(NewNumber, TEXT("then")));
    Wire(Mask, Clear, TEXT("TextureRenderTarget"));
    auto* Begin = Call(Graph, UKismetRenderingLibrary::StaticClass(), TEXT("BeginDrawCanvasToRenderTarget"), Pin(Clear, TEXT("then")));
    Wire(Mask, Begin, TEXT("TextureRenderTarget"));
    auto* Draw = Call(Graph, UCanvas::StaticClass(), TEXT("K2_DrawText"), Pin(Begin, TEXT("then")), Pin(Begin, TEXT("Canvas")));
    auto* Font = GetDefault<UTextRenderComponent>()->Font;
    GetDefault<UEdGraphSchema_K2>()->TrySetDefaultObject(*Pin(Draw, TEXT("RenderFont")), Font);
    Wire(Number, Draw, TEXT("RenderText"));
    const float MaskScale = DigitWorldSize * AmmoCanvasSizeCorrection * AmmoMaskResolution / (AmmoCardWidth * Font->GetMaxCharHeight());
    for (const auto& Input : { TPair<const TCHAR*, float>(TEXT("ScreenPosition"), AmmoMaskResolution * 0.5f),
        TPair<const TCHAR*, float>(TEXT("Scale"), MaskScale) })
    {
        auto* Vector = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeVector2D"));
        Pin(Vector, TEXT("X"))->DefaultValue = FString::SanitizeFloat(Input.Value);
        Pin(Vector, TEXT("Y"))->DefaultValue = FString::SanitizeFloat(Input.Value);
        Wire(Out(Vector), Draw, Input.Key);
    }
    Pin(Draw, TEXT("bCentreX"))->DefaultValue = TEXT("true");
    Pin(Draw, TEXT("bCentreY"))->DefaultValue = TEXT("true");
    Pin(Draw, TEXT("ShadowColor"))->DefaultValue = TEXT("(R=0,G=0,B=0,A=0)");
    auto* End = Call(Graph, UKismetRenderingLibrary::StaticClass(), TEXT("EndDrawCanvasToRenderTarget"), Pin(Draw, TEXT("then")));
    Wire(Pin(Begin, TEXT("Context")), End, TEXT("Context"));
    auto* Remembered = Set(Graph, Pin(End, TEXT("then")), TEXT("LastAmmoNumber"), Number);
    auto* HideFront = Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Remembered, Front);
    auto* HideRear = Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Pin(HideFront, TEXT("then")), Read(Graph, TEXT("RearDigits")));
    auto* Show = Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Pin(HideRear, TEXT("then")), Face);
    Pin(Show, TEXT("bNewVisibility"))->DefaultValue = TEXT("true");
}

// Transfer the active beacon values while using its own compiled noise and scan effects.
void UpdateAmmoMaterial(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Reader, UEdGraphPin* Tint, UEdGraphPin* Glow)
{
    auto* MID = Read(Graph, TEXT("AmmoMID"));
    auto* Ready = Branch(Graph, Exec, Valid(Graph, MID));
    auto* Color = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("SetVectorParameterValue"), Pin(Ready, TEXT("then")), MID);
    Pin(Color, TEXT("ParameterName"))->DefaultValue = TEXT("Tint");
    Wire(Tint, Color, TEXT("Value"));
    auto* Brightness = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("SetScalarParameterValue"), Pin(Color, TEXT("then")), MID);
    Pin(Brightness, TEXT("ParameterName"))->DefaultValue = TEXT("Glow");
    Wire(Glow, Brightness, TEXT("Value"));
    auto* Next = Pin(Brightness, TEXT("then"));
    for (const auto* Parameter : { TEXT("Opacity"), TEXT("Period") })
    {
        auto* Get = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("K2_GetScalarParameterValue"), Next, Reader);
        Pin(Get, TEXT("ParameterName"))->DefaultValue = Parameter;
        auto* SetValue = Call(Graph, UMaterialInstanceDynamic::StaticClass(), TEXT("SetScalarParameterValue"), Pin(Get, TEXT("then")), MID);
        Pin(SetValue, TEXT("ParameterName"))->DefaultValue = Parameter;
        Wire(Out(Get), SetValue, TEXT("Value"));
        Next = Pin(SetValue, TEXT("then"));
    }
    auto* BloomMID = Read(Graph, TEXT("AmmoBloomMID"));
    auto* HasWindow = Branch(Graph, Next, Valid(Graph, BloomMID));
    SetAmmoBloomAnchor(Graph, Pin(HasWindow, TEXT("then")), BloomMID);
}

// Keep drawing the local countdown if the stock beacon fades out before the pod lands.
void TickAmmoFace(UEdGraph* Graph, UEdGraphPin* Exec)
{
    auto* Face = Read(Graph, TEXT("AmmoFace"));
    auto* Ready = Branch(Graph, Exec, Valid(Graph, Read(Graph, TEXT("AmmoMID"))));
    auto* Update = Sequence(Graph, Pin(Ready, TEXT("then")));
    FaceStockCamera(Graph, Pin(Update, TEXT("then_0")), Face, AmmoFaceFront, AmmoFaceRear);
    DrawAmmoMask(Graph, Pin(Update, TEXT("then_1")), Face);
}
