// Render the fuel countdown with a separate instance of the stock world-space widget.

constexpr float FuelWidgetScale = 2.5f; // Match the digit size while preserving the stock font.

// Add a local world widget facing the same way as the stock fuel hologram.
void AddFuelDigitWidget(USimpleConstructionScript* SCS, USCS_Node* Root)
{
    auto* Node = SCS->CreateNode(UWidgetComponent::StaticClass(), TEXT("FuelDigitWidget"));
    auto* Widget = CastChecked<UWidgetComponent>(Node->ComponentTemplate);
    Widget->SetWidgetSpace(EWidgetSpace::World);
    Widget->SetPivot(FVector2D(0.5f, 1.0f)); // The bottom center is the alignment point on either face.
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

// Construct layout coordinates without depending on vector pin import syntax.
UEdGraphPin* FuelPoint(UEdGraph* Graph, UEdGraphPin* X, const TCHAR* DefaultY, const TCHAR* DefaultX = TEXT("0.0"))
{
    auto* Point = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeVector2D"));
    if (X) { Wire(X, Point, TEXT("X")); }
    else { Pin(Point, TEXT("X"))->DefaultValue = DefaultX; }
    Pin(Point, TEXT("Y"))->DefaultValue = DefaultY;
    return Out(Point);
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
    auto* Slot = Call(Graph, UWidgetLayoutLibrary::StaticClass(), TEXT("SlotAsCanvasSlot"));
    Wire(Text, Slot, TEXT("Widget"));
    auto* HasSlot = Branch(Graph, Created, Valid(Graph, Out(Slot)));
    // The clone uses the stock styling but aligns its own text box to the component pivot.
    auto* Anchor = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetAnchors"), Pin(HasSlot, TEXT("then")), Out(Slot));
    Pin(Anchor, TEXT("InAnchors"))->DefaultValue = TEXT("(Minimum=(X=0.5,Y=1.0),Maximum=(X=0.5,Y=1.0))");
    auto* Align = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetAlignment"), Pin(Anchor, TEXT("then")), Out(Slot));
    Wire(FuelPoint(Graph, nullptr, TEXT("1.0"), TEXT("0.5")), Align, TEXT("InAlignment"));
    auto* Position = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetPosition"), Pin(Align, TEXT("then")), Out(Slot));
    Wire(FuelPoint(Graph, nullptr, TEXT("0.0")), Position, TEXT("InPosition"));
    auto* AutoSize = Call(Graph, UCanvasPanelSlot::StaticClass(), TEXT("SetAutoSize"), Pin(Position, TEXT("then")), Out(Slot));
    Pin(AutoSize, TEXT("InbAutoSize"))->DefaultValue = TEXT("true");
    auto* ResetTransform = Call(Graph, UWidget::StaticClass(), TEXT("SetRenderTransform"), Pin(AutoSize, TEXT("then")), Text);
    auto* Component = Read(Graph, TEXT("FuelDigitWidget"));
    auto* Attach = Call(Graph, UWidgetComponent::StaticClass(), TEXT("SetWidget"), Pin(ResetTransform, TEXT("then")), Component);
    Wire(Out(Create), Attach, TEXT("Widget"));
    // The clone uses its own render target while sharing the source component's base material.
    auto* Material = Out(Call(Graph, UPrimitiveComponent::StaticClass(), TEXT("GetMaterial"), nullptr, SourceComponent));
    auto* Apply = Call(Graph, UPrimitiveComponent::StaticClass(), TEXT("SetMaterial"), Pin(Attach, TEXT("then")), Component);
    Wire(Material, Apply, TEXT("Material"));
    Set(Graph, Pin(Apply, TEXT("then")), TEXT("FuelDigitText"), Text);
}

// Convert the stock text's top center from Slate geometry to the source widget plane.
UEdGraphPin* PositionFuelDigits(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Source, UEdGraphPin* Widget, UEdGraphPin* Text)
{
    auto* Layout = USlateBlueprintLibrary::StaticClass();
    auto* DrawSize = Out(Call(Graph, UWidgetComponent::StaticClass(), TEXT("GetCurrentDrawSize"), nullptr, Source));
    auto* TextGeometry = Out(Call(Graph, UWidget::StaticClass(), TEXT("GetCachedGeometry"), nullptr, Text));
    auto* WidgetGeometry = Out(Call(Graph, UWidget::StaticClass(), TEXT("GetCachedGeometry"), nullptr, Widget));
    auto* TextSize = Call(Graph, Layout, TEXT("GetLocalSize"));
    auto* WidgetSize = Call(Graph, Layout, TEXT("GetLocalSize"));
    Wire(TextGeometry, TextSize, TEXT("Geometry"));
    Wire(WidgetGeometry, WidgetSize, TEXT("Geometry"));
    auto* CheckSize = Exec;
    for (auto* Size : { DrawSize, Out(TextSize), Out(WidgetSize) })
    {
        auto* Split = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakVector2D"));
        Wire(Size, Split, TEXT("InVec"));
        auto* HasWidth = Math(Graph, TEXT("Greater_FloatFloat"), Pin(Split, TEXT("X")), nullptr, TEXT("0.0"));
        auto* HasHeight = Math(Graph, TEXT("Greater_FloatFloat"), Pin(Split, TEXT("Y")), nullptr, TEXT("0.0"));
        CheckSize = Pin(Branch(Graph, CheckSize, Math(Graph, TEXT("BooleanAND"), HasWidth, HasHeight)), TEXT("then"));
    }
    auto* Width = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakVector2D"));
    Wire(Out(TextSize), Width, TEXT("InVec"));
    auto* HalfWidth = Math(Graph, TEXT("Multiply_FloatFloat"), Pin(Width, TEXT("X")), nullptr, TEXT("0.5"));
    auto* Absolute = Call(Graph, Layout, TEXT("LocalToAbsolute"));
    Wire(TextGeometry, Absolute, TEXT("Geometry"));
    Wire(FuelPoint(Graph, HalfWidth, TEXT("0.0")), Absolute, TEXT("LocalCoordinate"));
    auto* Local = Call(Graph, Layout, TEXT("AbsoluteToLocal"));
    Wire(WidgetGeometry, Local, TEXT("Geometry"));
    Wire(Out(Absolute), Local, TEXT("AbsoluteCoordinate"));
    auto* UV = Math(Graph, TEXT("Divide_Vector2DVector2D"), Out(Local), Out(WidgetSize));
    auto* Pivot = Out(Call(Graph, UWidgetComponent::StaticClass(), TEXT("GetPivot"), nullptr, Source));
    auto* Offset = Math(Graph, TEXT("Multiply_Vector2DVector2D"), Math(Graph, TEXT("Subtract_Vector2DVector2D"), Pivot, UV), DrawSize);
    auto* Plane = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakVector2D"));
    Wire(Offset, Plane, TEXT("InVec"));
    auto* Point = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeVector"));
    Wire(Pin(Plane, TEXT("X")), Point, TEXT("Y"));
    Wire(Pin(Plane, TEXT("Y")), Point, TEXT("Z"));
    auto* World = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("TransformLocation"));
    Wire(Out(Call(Graph, USceneComponent::StaticClass(), TEXT("K2_GetComponentToWorld"), nullptr, Source)), World, TEXT("T"));
    Wire(Out(Point), World, TEXT("Location"));
    auto* Up = Out(Call(Graph, USceneComponent::StaticClass(), TEXT("GetUpVector"), nullptr, Source));
    auto* Gap = Math(Graph, TEXT("Multiply_VectorFloat"), Up, nullptr, ProjectionGap);
    auto* Component = Read(Graph, TEXT("FuelDigitWidget"));
    auto* Move = Call(Graph, USceneComponent::StaticClass(), TEXT("K2_SetWorldLocation"), CheckSize, Component);
    Wire(Math(Graph, TEXT("Add_VectorVector"), Out(World), Gap), Move, TEXT("NewLocation"));
    auto* Resize = Call(Graph, UWidgetComponent::StaticClass(), TEXT("SetDrawSize"), Pin(Move, TEXT("then")), Component);
    Wire(DrawSize, Resize, TEXT("Size"));
    auto* SourceScale = Out(Call(Graph, USceneComponent::StaticClass(), TEXT("K2_GetComponentScale"), nullptr, Source));
    auto* Scale = Call(Graph, USceneComponent::StaticClass(), TEXT("SetWorldScale3D"), Pin(Resize, TEXT("then")), Component);
    Wire(Math(Graph, TEXT("Multiply_VectorFloat"), SourceScale, nullptr, *FString::SanitizeFloat(FuelWidgetScale)), Scale, TEXT("NewScale"));
    return Pin(Scale, TEXT("then"));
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
    auto* Placed = PositionFuelDigits(Graph, Pin(SetVisibility, TEXT("then")), SourceComponent, SourceWidget, SourceText);
    auto* ReadyFlag = Variable<UK2Node_VariableSet>(Graph, TEXT("FuelLayoutReady"), nullptr, nullptr);
    Pin(ReadyFlag, TEXT("FuelLayoutReady"))->DefaultValue = TEXT("true");
    Wire(Placed, ReadyFlag, TEXT("execute"));
    FaceStockCamera(Graph, Pin(ReadyFlag, TEXT("then")), Component, FRotator::ZeroRotator, FRotator(0.0f, 180.0f, 0.0f));
}

// Follow the source plane directly and switch off the generic text faces for fuel.
void BindFuelProjection(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Self, UEdGraphPin* MarkerRoot, UEdGraphPin* Widget)
{
    auto* Attach = Call(Graph, USceneComponent::StaticClass(), TEXT("K2_AttachToComponent"), Exec, MarkerRoot);
    Wire(Widget, Attach, TEXT("Parent"));
    Pin(Attach, TEXT("LocationRule"))->DefaultValue = TEXT("SnapToTarget");
    Pin(Attach, TEXT("RotationRule"))->DefaultValue = TEXT("SnapToTarget");
    Pin(Attach, TEXT("ScaleRule"))->DefaultValue = TEXT("KeepWorld");
    Pin(Attach, TEXT("bWeldSimulatedBodies"))->DefaultValue = TEXT("false");
    auto* Bound = Set(Graph, Pin(Attach, TEXT("then")), TEXT("HasProjection"), Out(Attach));
    auto* UsesWidget = Set(Graph, Bound, TEXT("FuelProjection"), Out(Attach));
    auto* Source = Set(Graph, UsesWidget, TEXT("SourceWidget"), Widget);
    auto* Hide = Call(Graph, AActor::StaticClass(), TEXT("SetActorHiddenInGame"), Source, Self);
    Pin(Hide, TEXT("bNewHidden"))->DefaultValue = TEXT("true");
    auto* Front = Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Pin(Hide, TEXT("then")), Read(Graph, TEXT("FrontDigits")));
    Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Pin(Front, TEXT("then")), Read(Graph, TEXT("RearDigits")));
}

// Show the fuel digits only after the current source and its layout pass this tick's checks.
void TickFuelProjection(UEdGraph* Graph, UEdGraphPin* Exec)
{
    auto* Fuel = Branch(Graph, Exec, Read(Graph, TEXT("FuelProjection")));
    auto* ClearReady = Variable<UK2Node_VariableSet>(Graph, TEXT("FuelLayoutReady"), nullptr, nullptr);
    Wire(Pin(Fuel, TEXT("then")), ClearReady, TEXT("execute"));
    auto* Tick = Sequence(Graph, Pin(ClearReady, TEXT("then")));
    auto* Source = Read(Graph, TEXT("SourceWidget"));
    auto* HasSource = Branch(Graph, Pin(Tick, TEXT("then_0")), Valid(Graph, Source));
    auto* Unbind = Variable<UK2Node_VariableSet>(Graph, TEXT("HasProjection"), nullptr, nullptr);
    Wire(Pin(HasSource, TEXT("else")), Unbind, TEXT("execute"));
    auto* ClearText = Variable<UK2Node_VariableSet>(Graph, TEXT("FuelDigitText"), nullptr, nullptr);
    Wire(Pin(Unbind, TEXT("then")), ClearText, TEXT("execute"));
    auto* Widget = Out(Call(Graph, UWidgetComponent::StaticClass(), TEXT("GetUserWidgetObject"), nullptr, Source));
    auto* Found = Pin(HasSource, TEXT("then"));
    auto* Text = FuelWidgetText(Graph, Found, Widget);
    auto* ComponentVisible = Out(Call(Graph, USceneComponent::StaticClass(), TEXT("IsVisible"), nullptr, Source));
    auto* TextVisible = Out(Call(Graph, UWidget::StaticClass(), TEXT("IsVisible"), nullptr, Text));
    auto* Label = Out(Call(Graph, UTextBlock::StaticClass(), TEXT("GetText"), nullptr, Text));
    auto* Empty = Call(Graph, UKismetTextLibrary::StaticClass(), TEXT("TextIsEmpty"));
    Wire(Label, Empty, TEXT("InText"));
    auto* HasLabel = Math(Graph, TEXT("Not_PreBool"), Out(Empty));
    auto* Visible = Branch(Graph, Found, Math(Graph, TEXT("BooleanAND"), ComponentVisible,
        Math(Graph, TEXT("BooleanAND"), TextVisible, HasLabel)));
    UpdateFuelDigits(Graph, Pin(Visible, TEXT("then")), Source, Widget, Text);

    auto* Ready = Read(Graph, TEXT("FuelLayoutReady"));
    auto* Show = Call(Graph, USceneComponent::StaticClass(), TEXT("SetVisibility"), Pin(Tick, TEXT("then_1")), Read(Graph, TEXT("FuelDigitWidget")));
    Wire(Ready, Show, TEXT("bNewVisibility"));
    auto* Hide = Call(Graph, AActor::StaticClass(), TEXT("SetActorHiddenInGame"), Pin(Show, TEXT("then")));
    Wire(Math(Graph, TEXT("Not_PreBool"), Ready), Hide, TEXT("bNewHidden"));
}
