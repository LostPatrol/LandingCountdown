// Exercise the generated marker Blueprint with rotating projection fixtures in an editor commandlet.

// Fail the offline check immediately if a Blueprint object field changed shape.
FObjectProperty* CheckedObjectField(UStruct* Owner, FName Name)
{
    auto* Field = FindFProperty<FObjectProperty>(Owner, Name);
    checkf(Field, TEXT("Missing test field %s.%s"), *Owner->GetName(), *Name.ToString());
    return Field;
}

// Call the marker's real Blueprint attachment event with a fixture surface.
void CheckBind(AActor* MarkerActor, USceneComponent* Rotor, UPrimitiveComponent* Surface, UStaticMeshComponent* Mesh)
{
    auto* Bind = MarkerActor->FindFunctionChecked(TEXT("BindProjection"));
    FStructOnScope Args(Bind);
    auto* Params = Args.GetStructMemory();
    for (const auto& Arg : TArray<TPair<FName, UObject*>>{
        TPair<FName, UObject*>(TEXT("Rotor"), Rotor), TPair<FName, UObject*>(TEXT("Surface"), Surface),
        TPair<FName, UObject*>(TEXT("TintMesh"), Mesh) })
    {
        CheckedObjectField(Bind, Arg.Key)->SetObjectPropertyValue_InContainer(Params, Arg.Value);
    }
    MarkerActor->ProcessEvent(Bind, Params);
    check(MarkerActor->GetRootComponent()->GetAttachParent() == Rotor);
}

// Assert the glyph has floor clearance, aligned faces, and the live source color.
void CheckHologram(UClass* MarkerClass)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    World->InitializeActorsForPlay(FURL());
    auto* Beacon = World->SpawnActor<AActor>();
    auto* Rotor = NewObject<USceneComponent>(Beacon, TEXT("StockRotor"));
    Beacon->SetRootComponent(Rotor);
    Rotor->RegisterComponent();
    auto* Surface = NewObject<UStaticMeshComponent>(Beacon, TEXT("StockPlane"));
    Surface->SetupAttachment(Rotor);
    Surface->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")));
    check(Surface->GetStaticMesh());
    Surface->SetRelativeLocation(FVector(0.0f, 0.0f, 100.0f)); // Representative center of the stock mesh plane.
    Surface->SetRelativeRotation(FRotator(90.0f, -90.0f, 0.0f));
    Surface->RegisterComponent();
    auto* Light = NewObject<UPointLightComponent>(Beacon, TEXT("StockLight"));
    Light->SetupAttachment(Rotor);
    Light->RegisterComponent();

    auto* MarkerActor = World->SpawnActor<AActor>(MarkerClass);
    MarkerActor->DispatchBeginPlay();
    auto* Front = CastChecked<UTextRenderComponent>(CheckedObjectField(MarkerClass, TEXT("FrontDigits"))
        ->GetObjectPropertyValue_InContainer(MarkerActor));
    auto* Rear = CastChecked<UTextRenderComponent>(CheckedObjectField(MarkerClass, TEXT("RearDigits"))
        ->GetObjectPropertyValue_InContainer(MarkerActor));
    check(Front->Text.IsEmpty() && Rear->Text.IsEmpty());
    Front->SetText(FText::AsCultureInvariant(TEXT("8")));
    Rear->SetText(Front->Text);
    auto* MarkerMID = Cast<UMaterialInstanceDynamic>(CheckedObjectField(MarkerClass, TEXT("TextMID"))
        ->GetObjectPropertyValue_InContainer(MarkerActor));
    checkf(MarkerMID, TEXT("The marker did not initialize its material (BeginPlay=%d)"), MarkerActor->HasActorBegunPlay());
    check(Front->GetMaterial(0) == MarkerMID && Rear->GetMaterial(0) == MarkerMID);
    auto* StockMID = Surface->CreateDynamicMaterialInstance(0, MarkerMID->Parent);
    check(StockMID);
    CheckBind(MarkerActor, Rotor, Surface, Surface);
    const auto Relative = MarkerActor->GetRootComponent()->GetRelativeTransform();
    const auto MinimumZ = Surface->Bounds.GetBox().Max.Z + FCString::Atof(ProjectionGap);
    check(FMath::IsNearlyEqual(MarkerActor->GetActorLocation().Z, MinimumZ, 0.05f));
    check(Front->Bounds.GetBox().Min.Z >= Surface->Bounds.GetBox().Max.Z);

    // Turn the real parent through a complete revolution without calling the marker's poller.
    const TArray<float> Yaws{ 0.0f, 45.0f, 90.0f, 180.0f, 270.0f, 360.0f };
    for (float Yaw : Yaws)
    {
        Rotor->SetRelativeRotation(FRotator(0.0f, Yaw, 0.0f));
        check(MarkerActor->GetRootComponent()->GetRelativeTransform().Equals(Relative, 0.001f));
        check(FVector::DotProduct(Front->GetForwardVector(), Surface->GetUpVector()) > 0.999f);
        check(FVector::DotProduct(Rear->GetForwardVector(), Front->GetForwardVector()) < -0.999f);
    }

    // Use visibly different variants to prove color comes from the current dynamic material.
    for (const auto& Color : { FLinearColor(1.0f, 0.5f, 0.0f), FLinearColor(0.0f, 0.75f, 1.0f) })
    {
        StockMID->SetVectorParameterValue(TEXT("Tint"), Color);
        MarkerActor->Tick(1.0f / 60.0f);
        check(MarkerMID->K2_GetVectorParameterValue(TEXT("Tint")).Equals(Color));
    }

    // Model the stock fuel canvas and vary its text color independently of the point light.
    auto* FuelMarker = World->SpawnActor<AActor>(MarkerClass);
    FuelMarker->DispatchBeginPlay();
    auto* FuelMID = CastChecked<UMaterialInstanceDynamic>(CheckedObjectField(MarkerClass, TEXT("TextMID"))
        ->GetObjectPropertyValue_InContainer(FuelMarker));
    auto* Widget = NewObject<UWidgetComponent>(Beacon, TEXT("FuelProjection"));
    Widget->SetupAttachment(Rotor);
    Widget->RegisterComponent();
    auto* FuelDisplay = NewObject<ULandingFuelProjectionFixture>(World);
    FuelDisplay->WidgetTree = NewObject<UWidgetTree>(FuelDisplay);
    auto* Panel = FuelDisplay->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass());
    FuelDisplay->WidgetTree->RootWidget = Panel;
    auto* FuelText = FuelDisplay->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TextBlock_0"));
    Panel->AddChild(FuelText);
    Widget->SetWidget(FuelDisplay);
    CheckBind(FuelMarker, Rotor, Widget, nullptr);
    check(FuelMarker->IsHidden());
    const FLinearColor WidgetTint(0.65f, 0.85f, 1.0f); // Make the parent widget's multiplier observable too.
    FuelDisplay->SetColorAndOpacity(WidgetTint);
    Light->SetLightColor(FLinearColor::Red);
    FuelText->SetColorAndOpacity(FSlateColor(FLinearColor::Green));
    FuelMarker->Tick(1.0f / 60.0f);
    check(!FuelMarker->IsHidden() && FuelMID->K2_GetVectorParameterValue(TEXT("Tint")).Equals(FLinearColor::Green * WidgetTint));
    Light->SetLightColor(FLinearColor::Yellow);
    FuelMarker->Tick(1.0f / 60.0f);
    check(FuelMID->K2_GetVectorParameterValue(TEXT("Tint")).Equals(FLinearColor::Green * WidgetTint));
    FuelText->SetColorAndOpacity(FSlateColor(FLinearColor::Blue));
    FuelMarker->Tick(1.0f / 60.0f);
    check(FuelMID->K2_GetVectorParameterValue(TEXT("Tint")).Equals(FLinearColor::Blue * WidgetTint));
    check(FVector::DotProduct(FuelMarker->GetActorForwardVector(), Widget->GetForwardVector()) > 0.999f);

    const FTransform BeforeDestroy = MarkerActor->GetActorTransform();
    Beacon->Destroy();
    check(IsValid(MarkerActor) && MarkerActor->GetActorTransform().Equals(BeforeDestroy, 0.01f));
    World->DestroyWorld(false);
    UE_LOG(LogTemp, Display, TEXT("PLC_HOLOGRAM_VERIFIED digits, clearance, shared 360-degree phase, live material/UMG tint, independent point light, beacon teardown"));
}
