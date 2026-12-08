// Render the fuel countdown with a separate instance of the stock world-space widget.

constexpr float FuelWidgetScale = 2.5f; // Match the digit size while preserving the stock font.
constexpr float FuelWidgetCenterHeight = 30.0f; // Keep the numeral baseline above the live message.

// Add a local world widget facing the same way as the stock fuel hologram.
void AddFuelDigitWidget(USimpleConstructionScript* SCS, USCS_Node* Root)
{
    auto* Node = SCS->CreateNode(UWidgetComponent::StaticClass(), TEXT("FuelDigitWidget"));
    auto* Widget = CastChecked<UWidgetComponent>(Node->ComponentTemplate);
    Widget->SetWidgetSpace(EWidgetSpace::World);
    Widget->SetRelativeLocation(FVector(0.0f, 0.0f, FuelWidgetCenterHeight));
    Widget->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Widget->SetVisibility(false);
    Widget->SetCastShadow(false);
    Root->AddChildNode(Node);
}

// Resolve the single text block in the stock fuel hologram canvas.
UEdGraphPin* FuelWidgetText(UEdGraph* Graph, UEdGraphPin*& Exec, UEdGraphPin* Widget)
{
    auto* HasWidget = Branch(Graph, Exec, Valid(Graph, Widget));
    auto* Tree = Read(Graph, TEXT("WidgetTree"), UUserWidget::StaticClass(), Widget);
    auto* HasTree = Branch(Graph, Pin(HasWidget, TEXT("then")), Valid(Graph, Tree));
    auto* Root = CastTo(Graph, Read(Graph, TEXT("RootWidget"), UWidgetTree::StaticClass(), Tree), UPanelWidget::StaticClass());
    auto* HasRoot = Branch(Graph, Pin(HasTree, TEXT("then")), Valid(Graph, Root));
    auto* Text = CastTo(Graph, Out(Call(Graph, UPanelWidget::StaticClass(), TEXT("GetChildAt"), nullptr, Root)), UTextBlock::StaticClass());
    Exec = Pin(Branch(Graph, Pin(HasRoot, TEXT("then")), Valid(Graph, Text)), TEXT("then"));
    return Text;
}

// Clone the stock class once so the digit uses its original font and UI material.
void CreateFuelDigits(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* SourceComponent, UEdGraphPin* SourceWidget)
{
    auto* Class = Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetObjectClass"));
    Wire(SourceWidget, Class, TEXT("Object"));
    auto* Create = Call(Graph, UWidgetBlueprintLibrary::StaticClass(), TEXT("Create"), Exec);
    Wire(Out(Class), Create, TEXT("WidgetType"));
    auto* Created = Pin(Create, TEXT("then"));
    auto* Text = FuelWidgetText(Graph, Created, Out(Create));
    auto* Component = Read(Graph, TEXT("FuelDigitWidget"));
    auto* Attach = Call(Graph, UWidgetComponent::StaticClass(), TEXT("SetWidget"), Created, Component);
    Wire(Out(Create), Attach, TEXT("Widget"));
    auto* Size = Call(Graph, UWidgetComponent::StaticClass(), TEXT("GetDrawSize"), nullptr, SourceComponent);
    auto* Resize = Call(Graph, UWidgetComponent::StaticClass(), TEXT("SetDrawSize"), Pin(Attach, TEXT("then")), Component);
    Wire(Out(Size), Resize, TEXT("Size"));
    auto* SourceScale = Out(Call(Graph, USceneComponent::StaticClass(), TEXT("K2_GetComponentScale"), nullptr, SourceComponent));
    auto* Scale = Call(Graph, USceneComponent::StaticClass(), TEXT("SetWorldScale3D"), Pin(Resize, TEXT("then")), Component);
    Wire(Math(Graph, TEXT("Multiply_VectorFloat"), SourceScale, nullptr, *FString::SanitizeFloat(FuelWidgetScale)), Scale, TEXT("NewScale"));
    // The clone uses its own render target while sharing the source component's base material.
    auto* Material = Out(Call(Graph, UPrimitiveComponent::StaticClass(), TEXT("GetMaterial"), nullptr, SourceComponent));
    auto* Apply = Call(Graph, UPrimitiveComponent::StaticClass(), TEXT("SetMaterial"), Pin(Scale, TEXT("then")), Component);
    Wire(Material, Apply, TEXT("Material"));
    Set(Graph, Pin(Apply, TEXT("then")), TEXT("FuelDigitText"), Text);
}

// Use the live source widget's appearance and the current countdown label on the local copy.
void UpdateFuelDigits(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* SourceComponent,
    UEdGraphPin* SourceWidget, UEdGraphPin* SourceText)
{
    auto* Local = Read(Graph, TEXT("FuelDigitText"));
    auto* Update = Sequence(Graph, Exec);
    auto* Existing = Branch(Graph, Pin(Update, TEXT("then_0")), Valid(Graph, Local));
    CreateFuelDigits(Graph, Pin(Existing, TEXT("else")), SourceComponent, SourceWidget);
    auto* Ready = Branch(Graph, Pin(Update, TEXT("then_1")), Valid(Graph, Local));
    auto* Front = Read(Graph, TEXT("FrontDigits"));
    auto* Component = Read(Graph, TEXT("FuelDigitWidget"));
    auto* Label = Call(Graph, UTextBlock::StaticClass(), TEXT("SetText"), Pin(Ready, TEXT("then")), Local);
    Wire(Read(Graph, TEXT("Text"), UTextRenderComponent::StaticClass(), Front), Label, TEXT("InText"));
    auto* Widget = Call(Graph, UWidgetComponent::StaticClass(), TEXT("GetUserWidgetObject"), nullptr, Component);
    auto* RootTint = Call(Graph, UUserWidget::StaticClass(), TEXT("SetColorAndOpacity"), Pin(Label, TEXT("then")), Out(Widget));
    Wire(Read(Graph, TEXT("ColorAndOpacity"), UUserWidget::StaticClass(), SourceWidget), RootTint, TEXT("InColorAndOpacity"));
    auto* Color = Call(Graph, UTextBlock::StaticClass(), TEXT("SetColorAndOpacity"), Pin(RootTint, TEXT("then")), Local);
    Wire(Read(Graph, TEXT("ColorAndOpacity"), UTextBlock::StaticClass(), SourceText), Color, TEXT("InColorAndOpacity"));
    auto* Alpha = Call(Graph, UWidget::StaticClass(), TEXT("GetRenderOpacity"), nullptr, SourceText);
    auto* SetAlpha = Call(Graph, UWidget::StaticClass(), TEXT("SetRenderOpacity"), Pin(Color, TEXT("then")), Local);
    Wire(Out(Alpha), SetAlpha, TEXT("InOpacity"));
    auto* Visibility = Call(Graph, UWidget::StaticClass(), TEXT("GetVisibility"), nullptr, SourceText);
    auto* SetVisibility = Call(Graph, UWidget::StaticClass(), TEXT("SetVisibility"), Pin(SetAlpha, TEXT("then")), Local);
    Wire(Out(Visibility), SetVisibility, TEXT("InVisibility"));
    auto* HideFront = Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Pin(SetVisibility, TEXT("then")), Front);
    auto* HideRear = Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Pin(HideFront, TEXT("then")), Read(Graph, TEXT("RearDigits")));
    auto* Show = Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Pin(HideRear, TEXT("then")), Component);
    Pin(Show, TEXT("bNewVisibility"))->DefaultValue = TEXT("true");
    FaceStockCamera(Graph, Pin(Show, TEXT("then")), Component, FRotator::ZeroRotator, FRotator(0.0f, 180.0f, 0.0f));
}
