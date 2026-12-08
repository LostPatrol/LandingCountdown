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
    auto* Inset = FindFProperty<FFloatProperty>(Bind, TEXT("TopInset"));
    check(Inset);
    Inset->SetPropertyValue_InContainer(Params, Mesh ? FCString::Atof(MeshTopInset) : 0.0f);
    MarkerActor->ProcessEvent(Bind, Params);
    check(MarkerActor->GetRootComponent()->GetAttachParent() == (Mesh ? Rotor : Surface));
}

// Advance layout without a GPU render target in the editor commandlet.
void PaintFuelCheck(const TSharedRef<SWidget>& Slate, const FVector2D& Size)
{
    Slate->SlatePrepass();
    FHittestGrid Grid;
    Grid.SetHittestArea(FVector2D::ZeroVector, Size);
    const FPaintArgs Args(nullptr, Grid, FVector2D::ZeroVector, 0.0, 0.0f);
    const auto Window = SNew(SWindow).ClientSize(Size);
    FSlateWindowElementList Elements(Window);
    Slate->Paint(Args, FGeometry::MakeRoot(Size, FSlateLayoutTransform()), FSlateRect(0, 0, Size.X, Size.Y),
        Elements, 0, FWidgetStyle(), true);
}

// Assert the glyph has floor clearance, aligned faces, and the live source color.
void CheckHologram(UClass* MarkerClass)
{
    // Commandlets skip Slate startup. The null renderer lets the fuel fixture arrange and paint widgets headlessly.
    if (!FSlateApplication::IsInitialized())
    {
        FSlateApplication::Create();
        auto& RendererModule = FModuleManager::LoadModuleChecked<ISlateNullRendererModule>(TEXT("SlateNullRenderer"));
        check(FSlateApplication::Get().InitializeRenderer(RendererModule.CreateSlateNullRenderer(), true));
    }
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
    const auto VisibleTop = Surface->Bounds.GetBox().Max.Z - Surface->Bounds.BoxExtent.Z * FCString::Atof(MeshTopInset);
    const auto MinimumZ = VisibleTop + FCString::Atof(ProjectionGap);
    check(FMath::IsNearlyEqual(MarkerActor->GetActorLocation().Z, MinimumZ, 0.05f));
    check(Front->Bounds.GetBox().Min.Z >= VisibleTop);

    // Turn the real parent through a complete revolution without calling the marker's poller.
    const TArray<float> Yaws{ 0.0f, 45.0f, 90.0f, 180.0f, 270.0f, 360.0f };
    for (float Yaw : Yaws)
    {
        Rotor->SetRelativeRotation(FRotator(0.0f, Yaw, 0.0f));
        check(MarkerActor->GetRootComponent()->GetRelativeTransform().Equals(Relative, 0.001f));
        check(FVector::DotProduct(Front->GetForwardVector(), Surface->GetUpVector()) > 0.999f);
        check(FVector::DotProduct(Rear->GetForwardVector(), Front->GetForwardVector()) < -0.999f);
    }

    // Vary tint and glow to check that both follow the active material.
    struct FStyleSample
    {
        FLinearColor Tint;
        float Glow;
    };
    const FStyleSample Styles[] = {
        { FLinearColor(1.0f, 0.5f, 0.0f), 5.0f },
        { FLinearColor(0.0f, 0.75f, 1.0f), 3.0f },
    };
    for (const auto& Style : Styles)
    {
        StockMID->SetVectorParameterValue(TEXT("Tint"), Style.Tint);
        StockMID->SetScalarParameterValue(TEXT("Glow"), Style.Glow);
        MarkerActor->Tick(1.0f / 60.0f);
        check(MarkerMID->K2_GetVectorParameterValue(TEXT("Tint")).Equals(Style.Tint));
        check(FMath::IsNearlyEqual(MarkerMID->K2_GetScalarParameterValue(TEXT("Glow")), Style.Glow));
    }

    // The fuel label uses the source text geometry, even with canvas padding and an off-center pivot.
    auto* FuelMarker = World->SpawnActor<AActor>(MarkerClass);
    FuelMarker->DispatchBeginPlay();
    auto* Widget = NewObject<UWidgetComponent>(Beacon, TEXT("FuelProjection"));
    Widget->SetupAttachment(Rotor);
    const FVector2D DrawSize(400.0f, 280.0f);
    const FVector2D Pivot(0.25f, 0.65f);
    Widget->SetDrawSize(DrawSize);
    Widget->SetPivot(Pivot);
    Widget->SetRelativeScale3D(FVector(1.0f, 0.6f, 0.5f));
    Widget->RegisterComponent();
    auto* FuelDisplay = CreateWidget<ULandingFuelProjectionFixture>(World, ULandingFuelProjectionFixture::StaticClass());
    auto* FuelText = CastChecked<UTextBlock>(FuelDisplay->WidgetTree->FindWidget(TEXT("TextBlock_0")));
    Widget->SetWidget(FuelDisplay);
    CheckBind(FuelMarker, Rotor, Widget, nullptr);
    auto* FuelDigits = CastChecked<UWidgetComponent>(CheckedObjectField(MarkerClass, TEXT("FuelDigitWidget"))
        ->GetObjectPropertyValue_InContainer(FuelMarker));
    auto* FuelLabel = CastChecked<UTextRenderComponent>(CheckedObjectField(MarkerClass, TEXT("FrontDigits"))
        ->GetObjectPropertyValue_InContainer(FuelMarker));
    FuelLabel->SetText(FText::AsCultureInvariant(TEXT("8")));
    FuelMarker->Tick(1.0f / 60.0f);
    check(FuelMarker->IsHidden() && !FuelDigits->IsVisible() && !FuelLabel->IsVisible());

    const FLinearColor WidgetTint(0.65f, 0.85f, 1.0f);
    FuelDisplay->SetColorAndOpacity(WidgetTint);
    Light->SetLightColor(FLinearColor::Red);
    FuelText->SetColorAndOpacity(FSlateColor(FLinearColor::Green));
    const auto SourceSlate = FuelDisplay->TakeWidget();
    for (const FVector2D TextPosition : { FVector2D(70.0f, 130.0f), FVector2D(106.0f, 182.0f) })
    {
        CastChecked<UCanvasPanelSlot>(FuelText->Slot)->SetPosition(TextPosition);
        PaintFuelCheck(SourceSlate, DrawSize);
        Rotor->AddLocalRotation(FRotator(0.0f, 40.0f, 0.0f));
        FuelMarker->Tick(1.0f / 60.0f);
        const FVector2D Offset = DrawSize * Pivot - TextPosition - FVector2D(80.0f, 0.0f);
        const FVector Expected = Widget->GetComponentTransform().TransformPosition(FVector(0.0f, Offset.X, Offset.Y))
            + Widget->GetUpVector() * FCString::Atof(ProjectionGap);
        check(!FuelMarker->IsHidden() && FuelDigits->IsVisible());
        check(FuelDigits->GetComponentLocation().Equals(Expected, 0.05f));
    }
    auto* DigitDisplay = FuelDigits->GetUserWidgetObject();
    auto* DigitText = CastChecked<UTextBlock>(DigitDisplay->WidgetTree->FindWidget(TEXT("TextBlock_0")));
    const auto* DigitSlot = CastChecked<UCanvasPanelSlot>(DigitText->Slot);
    check(DigitText->GetText().ToString() == TEXT("8") && DigitText->ColorAndOpacity.GetSpecifiedColor().Equals(FLinearColor::Green));
    check(DigitDisplay->ColorAndOpacity.Equals(WidgetTint));
    check(DigitSlot->GetAnchors().Minimum == FuelDigits->GetPivot() && DigitSlot->GetAlignment() == FuelDigits->GetPivot());
    const auto DigitSlate = DigitDisplay->TakeWidget();
    PaintFuelCheck(DigitSlate, DrawSize);
    const FGeometry& DigitGeometry = DigitText->GetCachedGeometry();
    const auto DigitSize = DigitGeometry.GetLocalSize();
    const auto BottomCenter = DigitGeometry.LocalToAbsolute(FVector2D(DigitSize.X * 0.5f, DigitSize.Y));
    check(DigitSize.X > 0.0f && DigitSize.Y > 0.0f);
    check(DigitDisplay->GetCachedGeometry().AbsoluteToLocal(BottomCenter).Equals(DrawSize * FuelDigits->GetPivot(), 1.0f));
    Widget->DestroyComponent();
    FuelMarker->Tick(1.0f / 60.0f);
    check(FuelMarker->IsHidden() && !FuelDigits->IsVisible());
    check(!FindFProperty<FBoolProperty>(MarkerClass, TEXT("HasProjection"))->GetPropertyValue_InContainer(FuelMarker));

    const FTransform BeforeDestroy = MarkerActor->GetActorTransform();
    Beacon->Destroy();
    check(IsValid(MarkerActor) && MarkerActor->GetActorTransform().Equals(BeforeDestroy, 0.01f));
    World->DestroyWorld(false);
    UE_LOG(LogTemp, Display, TEXT("PLC_HOLOGRAM_VERIFIED clearance, rotation, tint, fuel layout and beacon teardown"));
}

// Reproduce the expanded pod routes with stock asset names, curve endpoints, and material tints.
void CheckAdditionalPods(UClass* ObserverClass, const FHologramClasses& Visuals)
{
    struct FCase
    {
        const TCHAR* Pod;
        const TCHAR* Beacon;
        int32 Seconds;
        FLinearColor Tint;
    };
    // Use the stock curve endpoints and the visible hologram materials' Tint values.
    const FCase Cases[] = {
        { TEXT("BP_ResonanceScannerPod_C"), TEXT("BP_ScannerPod_Beacon_C"), 15, FLinearColor(1, 0.083333f, 0) },
        { TEXT("BP_SupplyPod_Spawn_C"), TEXT("BP_SupplyPod_Spawn_Beacon_C"), 6, FLinearColor(0.102079f, 1, 0) },
        { TEXT("BP_LiftPod_C"), TEXT("BP_RocketAttachmentPodBeacon_C"), 15, FLinearColor(1, 0.083333f, 0) },
        { TEXT("BP_RockCrackerPod_C"), TEXT("BP_RockCrackerPod_Beacon_C"), 15, FLinearColor(1, 0.083333f, 0) },
        { TEXT("BP_CleanupPod_C"), TEXT("BP_CleanupPod_Beacon_C"), 10, FLinearColor(0, 1, 0.583333f) },
        { TEXT("BP_CleanupPod_WalkingPlagueHeart_C"), TEXT("BP_CleanupPod_Beacon_WalkingPlagueheart_C"), 10, FLinearColor(0, 1, 0.583333f) },
        { TEXT("BP_ExpeniteSamplePod_C"), TEXT("BP_SamplePod_Beacon_C"), 15, FLinearColor(1, 0.083333f, 0) },
        { TEXT("BP_ExplosiveBarrelDispenser_Platform_C"), TEXT("BP_BarrelDispenserBeacon_C"), 15, FLinearColor(1, 0, 0.046042f) },
        { TEXT("BP_MorkiteExtractorPod_C"), TEXT("BP_MorkiteExtractorPod_Beacon_C"), 15, FLinearColor(1, 0.083333f, 0) },
    };
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    World->InitializeActorsForPlay(FURL());
    World->SetGameState(World->SpawnActor<AGameStateBase>());
    auto* Observer = World->SpawnActor<AActor>(ObserverClass);
    Observer->DispatchBeginPlay();
    auto* Poll = Observer->FindFunctionChecked(TEXT("PollLanding"));
    Observer->ProcessEvent(Poll, nullptr);

    auto* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
    auto* Material = LoadObject<UMaterial>(nullptr, *(FString(Mount) + HologramMaterial + TEXT(".") + HologramMaterial));
    TArray<ARessuplyPod*> Pods;
    TArray<USceneComponent*> Rotors;
    for (const auto& Case : Cases)
    {
        // Leave a closer generic beacon at each target and put the matching beacon slightly off-center.
        const FVector Target(600.0f + Pods.Num() * 450.0f, 0.0f, 0.0f);
        FActorSpawnParameters Params;
        Params.Name = FName(*(FString(Case.Pod) + TEXT("_Check")));
        auto* Pod = World->SpawnActor<ARessuplyPod>(ARessuplyPod::StaticClass(), Target, FRotator::ZeroRotator, Params);
        Pod->TargetLocation = Target;
        Pod->State = ERessuplyPodState::Dropping;
        Pod->TargetDropTime = Case.Seconds;
        Pod->DropCurve = NewObject<UCurveFloat>(Pod);
        Pod->DropCurve->FloatCurve.AddKey(0.0f, 0.0f);
        Pod->DropCurve->FloatCurve.AddKey(Case.Seconds, 1.0f);
        Pods.Add(Pod);

        World->SpawnActor<AActor>(Visuals.SupplyBeacon, Target, FRotator::ZeroRotator);
    }

    const FVector FuelTarget(4800.0f, 0.0f, 0.0f); // Keep the late fuel beacon outside the mesh cases.
    FActorSpawnParameters FuelParams;
    FuelParams.Name = TEXT("BP_Salvage_FuelPod_C_LateBeaconCheck");
    auto* FuelPod = World->SpawnActor<ARessuplyPod>(ARessuplyPod::StaticClass(), FuelTarget, FRotator::ZeroRotator, FuelParams);
    FuelPod->TargetLocation = FuelTarget;
    FuelPod->State = ERessuplyPodState::Dropping;
    FuelPod->TargetDropTime = Pods[0]->TargetDropTime;
    FuelPod->DropCurve = Pods[0]->DropCurve;

    // Advance the fixture in short steps and drive progress from the world clock after tick clamping.
    constexpr int32 SampleSteps = 5;
    constexpr float StepSeconds = 0.10f;
    Observer->ProcessEvent(Poll, nullptr);
    const float Start = World->GetTimeSeconds();
    for (int32 Step = 0; Step < SampleSteps; ++Step) { World->Tick(LEVELTICK_All, StepSeconds); }
    const float Progress = World->GetTimeSeconds() - Start;
    check(Progress >= 0.4f && Progress < 1.0f);
    for (auto* Pod : Pods) { Pod->ServerDropProgress = Progress; }
    FuelPod->ServerDropProgress = Progress;
    Observer->ProcessEvent(Poll, nullptr);

    // The stock signals may replicate later than the pods. Generic decoys must stay unused.
    int32 WaitingMarkers = 0;
    AActor* WaitingFuel = nullptr;
    for (TActorIterator<AActor> It(World, Visuals.Marker); It; ++It)
    {
        check(It->IsHidden() && !It->GetRootComponent()->GetAttachParent());
        if (FMath::IsNearlyEqual(It->GetActorLocation().X, FuelTarget.X)) { WaitingFuel = *It; }
        ++WaitingMarkers;
    }
    check(WaitingMarkers == UE_ARRAY_COUNT(Cases) + 1 && WaitingFuel);
    auto* FuelBeacon = World->SpawnActor<AActor>(Visuals.FuelBeacon, FuelTarget, FRotator::ZeroRotator);
    for (const auto& Case : Cases)
    {
        FActorSpawnParameters Params;
        Params.Name = FName(*(FString(Case.Beacon) + TEXT("_Check")));
        const FVector Location = Pods[Rotors.Num()]->TargetLocation + FVector(24.0f, 0, 0);
        auto* Beacon = World->SpawnActor<AActor>(Visuals.SupplyBeacon, Location, FRotator::ZeroRotator, Params);
        auto* Rotor = CastChecked<USceneComponent>(CheckedObjectField(Visuals.SupplyBeacon, TEXT("RotatingScene"))
            ->GetObjectPropertyValue_InContainer(Beacon));
        auto* Mesh = CastChecked<UStaticMeshComponent>(CheckedObjectField(Visuals.SupplyBeacon, TEXT("Mesh_Hologram1"))
            ->GetObjectPropertyValue_InContainer(Beacon));
        Mesh->SetStaticMesh(Plane);
        Mesh->SetRelativeRotation(FRotator(90, -90, 0));
        Mesh->CreateDynamicMaterialInstance(0, Material)->SetVectorParameterValue(TEXT("Tint"), Case.Tint);
        Rotors.Add(Rotor);
    }
    Observer->ProcessEvent(Poll, nullptr);
    auto* FuelSurface = CheckedObjectField(Visuals.FuelBeacon, TEXT("Widget"))->GetObjectPropertyValue_InContainer(FuelBeacon);
    check(WaitingFuel->IsHidden() && WaitingFuel->GetRootComponent()->GetAttachParent() == FuelSurface);
    TSet<int32> Checked;
    for (TActorIterator<AActor> It(World, Visuals.Marker); It; ++It)
    {
        auto* MarkerActor = *It;
        if (MarkerActor == WaitingFuel) { continue; }
        const int32 Index = Rotors.IndexOfByKey(MarkerActor->GetRootComponent()->GetAttachParent());
        check(Index != INDEX_NONE && !Checked.Contains(Index));
        Checked.Add(Index);
        const auto& Case = Cases[Index];
        if (!MarkerActor->HasActorBegunPlay()) { MarkerActor->DispatchBeginPlay(); }
        MarkerActor->Tick(1.0f / 60.0f);
        check(!MarkerActor->IsHidden());
        auto* Text = CastChecked<UTextRenderComponent>(CheckedObjectField(Visuals.Marker, TEXT("FrontDigits"))
            ->GetObjectPropertyValue_InContainer(MarkerActor));
        checkf(Text->Text.ToString() == FString::FromInt(Case.Seconds), TEXT("Unexpected countdown for %s: %s"),
            Case.Pod, *Text->Text.ToString());
        auto* MID = CastChecked<UMaterialInstanceDynamic>(Text->GetMaterial(0));
        check(MID->K2_GetVectorParameterValue(TEXT("Tint")).Equals(Case.Tint));
        UE_LOG(LogTemp, Display, TEXT("PLC_POD_VERIFIED %s %s %d"), Case.Pod, Case.Beacon, Case.Seconds);
    }
    check(Checked.Num() == UE_ARRAY_COUNT(Cases));
    for (auto* Pod : Pods) { Pod->State = ERessuplyPodState::Landed; }
    FuelPod->State = ERessuplyPodState::Landed;
    Observer->ProcessEvent(Poll, nullptr);
    TActorIterator<AActor> Remaining(World, Visuals.Marker);
    check(!Remaining);
    World->DestroyWorld(false);
}
