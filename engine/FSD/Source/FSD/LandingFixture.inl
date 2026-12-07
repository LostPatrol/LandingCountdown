// Add an isolated Shipping smoke map that calls the existing native pod placement method.

// The smoke fixture lives in a distinct mount and stays out of the installable Pak.
constexpr TCHAR FixtureMount[] = TEXT("/Game/PodLandingFixture/");
constexpr TCHAR FixtureMap[] = TEXT("PLC_TestMap");
// Only the isolated diagnostic uses a direct address. Normal multiplayer uses the game lobby.
constexpr TCHAR FixtureJoin[] = TEXT("open 127.0.0.1:17859");

// Resolve a stock runtime class against an authoring declaration at its original asset path.
UClass* StockClass(const TCHAR* Package)
{
    const FString Short = FPackageName::GetShortName(Package);
    auto* Placeholder = Make(ARessuplyPod::StaticClass(), Package, *Short);
    Save(Placeholder);
    return Placeholder->GeneratedClass;
}

// Drop one stock actor at a controlled coordinate through its stock FSD method.
UEdGraphPin* Drop(UEdGraph* Graph, UEdGraphPin* Exec, const TCHAR* Package, const FVector& Point)
{
    auto* Drop = Call(Graph, ARessuplyPod::StaticClass(), TEXT("DropToTarget"), Exec);
    ClassPin(Drop, TEXT("podClass"), StockClass(Package));
    auto* Location = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeVector"));
    Pin(Location, TEXT("X"))->DefaultValue = FString::SanitizeFloat(Point.X);
    Pin(Location, TEXT("Y"))->DefaultValue = FString::SanitizeFloat(Point.Y);
    Pin(Location, TEXT("Z"))->DefaultValue = FString::SanitizeFloat(Point.Z);
    Wire(Out(Location), Drop, TEXT("Location"));
    auto* Player = Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetPlayerController"));
    Wire(Out(Player), Drop, TEXT("requester"));
    return Pin(Drop, TEXT("then"));
}

// Start the same stock beacon class a normal order would put at the test location.
UEdGraphPin* Signal(UEdGraph* Graph, UEdGraphPin* Exec, const TCHAR* Package, const TCHAR* Name, const TCHAR* Point)
{
    const FString ClassPath = FString(Package) + TEXT(".") + Name + TEXT("_C");
    auto* Beacon = FindObject<UClass>(nullptr, *ClassPath);
    check(Beacon);
    auto* Transform = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeTransform"));
    Pin(Transform, TEXT("Location"))->DefaultValue = Point;
    auto* Spawn = Node<UK2Node_SpawnActorFromClass>(Graph);
    Spawn->AllocateDefaultPins();
    ClassPin(Spawn, TEXT("Class"), Beacon);
    Pin(Spawn, TEXT("CollisionHandlingOverride"))->DefaultValue = TEXT("AlwaysSpawn");
    Wire(Out(Transform), Spawn, TEXT("SpawnTransform"));
    Wire(Exec, Spawn, TEXT("execute"));
    return Pin(Spawn, TEXT("then"));
}

// Generate the test level and keep every stock-path fixture out of the runtime whitelist.
void GenerateFixture(UClass* Observer)
{
    constexpr TCHAR TriggerName[] = TEXT("BP_TriggerDrops");
    auto* Trigger = Make(AActor::StaticClass(), FString(FixtureMount) + TriggerName, TriggerName);
    auto* Graph = Trigger->UbergraphPages[0];
    auto* Begin = Node<UK2Node_Event>(Graph);
    Begin->EventReference.SetExternalMember(TEXT("ReceiveBeginPlay"), AActor::StaticClass());
    Begin->bOverrideFunction = true;
    Begin->AllocateDefaultPins();
    auto* Authority = Branch(Graph, Pin(Begin, TEXT("then")), Out(Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("IsServer"))));
    auto* JoinOption = Call(Graph, UGameplayStatics::StaticClass(), TEXT("HasLaunchOption"));
    Pin(JoinOption, TEXT("OptionToCheck"))->DefaultValue = TEXT("PLCJoin");
    auto* JoinPeer = Branch(Graph, Pin(Authority, TEXT("then")), Out(JoinOption));
    auto* JoinDelay = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("Delay"), Pin(JoinPeer, TEXT("then")));
    Pin(JoinDelay, TEXT("Duration"))->DefaultValue = TEXT("0.75"); // Wait for the bootstrap map to finish BeginPlay.
    auto* Open = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("ExecuteConsoleCommand"), Pin(JoinDelay, TEXT("then")));
    Pin(Open, TEXT("Command"))->DefaultValue = FixtureJoin;
    auto* WaitForPeer = Call(Graph, UGameplayStatics::StaticClass(), TEXT("HasLaunchOption"));
    Pin(WaitForPeer, TEXT("OptionToCheck"))->DefaultValue = TEXT("PLCRemote");
    auto* WaitDuration = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectFloat"));
    Wire(Out(WaitForPeer), WaitDuration, TEXT("bPickA"));
    Pin(WaitDuration, TEXT("A"))->DefaultValue = TEXT("18.0"); // Allow the loopback guest to finish map travel.
    Pin(WaitDuration, TEXT("B"))->DefaultValue = TEXT("2.0");  // Standalone needs only the local controller.
    auto* Wait = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("Delay"), Pin(JoinPeer, TEXT("else")));
    Wire(Out(WaitDuration), Wait, TEXT("Duration"));
    // Use separate coordinates so each actor and signal can be matched by the trace.
    auto* Next = Signal(Graph, Pin(Wait, TEXT("then")), BeaconPackage, BeaconName, TEXT("700,0,0"));
    Next = Signal(Graph, Next, FuelBeaconPackage, FuelBeaconName, TEXT("1700,0,0"));
    Next = Drop(Graph, Next, TEXT("/Game/WeaponsNTools/SupplyPod/BP_SupplyPod_Ammo"), FVector(700, 0, 0));
    Next = Drop(Graph, Next, TEXT("/Game/GameElements/Objectives/Facility/Tethers/BP_HackingPod"), FVector(700, 900, 0));
    Next = Drop(Graph, Next, TEXT("/Game/LevelElements/Refinery/BP_Refinery_Extractor"), FVector(700, -900, 0));
    Drop(Graph, Next, TEXT("/Game/GameElements/Objectives/Salvage/BP_Salvage_FuelPod"), FVector(1700, 0, 0));
    Save(Trigger);

    constexpr TCHAR FloorName[] = TEXT("BP_TestFloor");
    auto* Floor = Make(AActor::StaticClass(), FString(FixtureMount) + FloorName, FloorName);
    auto* Root = Floor->SimpleConstructionScript->CreateNode(UBoxComponent::StaticClass(), TEXT("Floor"));
    auto* Box = CastChecked<UBoxComponent>(Root->ComponentTemplate);
    Box->SetBoxExtent(FVector(2500.0f, 2500.0f, 100.0f));
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->SimpleConstructionScript->AddNode(Root);
    Save(Floor);

    auto* Package = CreatePackage(*(FString(FixtureMount) + FixtureMap));
    auto* World = UWorld::CreateWorld(EWorldType::Editor, false, FixtureMap, Package);
    World->GetWorldSettings()->DefaultGameMode = AGameModeBase::StaticClass();
    const FVector FloorLocation(0.0f, 0.0f, -100.0f);
    const FVector PlayerLocation(0.0f, 0.0f, 100.0f);
    check(World->SpawnActor(Floor->GeneratedClass, &FloorLocation));
    check(World->SpawnActor(APlayerStart::StaticClass(), &PlayerLocation));
    if (Observer) { check(World->SpawnActor(Observer)); }
    check(World->SpawnActor(Trigger->GeneratedClass));
    const auto Path = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetMapPackageExtension());
    check(UPackage::SavePackage(Package, World, RF_Public | RF_Standalone, *Path, GError, nullptr, false, true, SAVE_NoError));
}
