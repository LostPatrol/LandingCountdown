// Generate a Blueprint-only world marker and timestamp probe for stock drop pods.
#include "LandingAuthor.h"
#include "StockPods.h"

#include "AssetRegistry/AssetRegistryState.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/TextRenderActor.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/SaveGame.h"
#include "HAL/FileManager.h"
#include "K2Node_CallArrayFunction.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_EnumEquality.h"
#include "K2Node_Event.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_GetEnumeratorNameAsString.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Self.h"
#include "K2Node_SpawnActorFromClass.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/BlueprintMapLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetArrayLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/KismetTextLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "Components/BoxComponent.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, FSD, "FSD");

namespace
{
// Own only the initializer and receipt. The beacon reference resolves against the base game.
constexpr TCHAR Mount[] = TEXT("/Game/LandingCountdown/");
constexpr TCHAR Init[] = TEXT("InitCave");
constexpr TCHAR Receipt[] = TEXT("SG_LandingTrace");
constexpr TCHAR BeaconPackage[] = TEXT("/Game/WeaponsNTools/SupplyPod/BP_SupplyPod_Beacon");
constexpr TCHAR BeaconName[] = TEXT("BP_SupplyPod_Beacon");
// Salvage uses a standalone beacon class, outside the resupply beacon hierarchy.
constexpr TCHAR FuelBeaconPackage[] = TEXT("/Game/GameElements/Objectives/Salvage/BP_SalvageFuelCells_Beacon");
constexpr TCHAR FuelBeaconName[] = TEXT("BP_SalvageFuelCells_Beacon");

// Polling cadence, marker height in cm and Shipping-safe receipt name.
constexpr TCHAR PollPeriod[] = TEXT("0.10");
constexpr TCHAR MarkerHeight[] = TEXT("0.0,0.0,120.0");
constexpr TCHAR TraceSlot[] = TEXT("PLC_LandingTrace");
// Leave enough time for several samples before trusting a replicated progress rate.
constexpr TCHAR RateSampleWindow[] = TEXT("0.40");
// Briefly favor the stock 1x rate when the early estimate differs only by replication jitter.
constexpr TCHAR RateWarmupTime[] = TEXT("1.0");
constexpr TCHAR NominalRateTolerance[] = TEXT("0.05");

#include "LandingGraph.inl"

// Create an owned Blueprint or an editor-only reference to a game package.
UBlueprint* Make(UClass* Parent, const FString& Package, const TCHAR* Name)
{
    return FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(*Package), FName(Name), BPTYPE_Normal,
        UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
}

// Compile and serialize the graph before allowing it into the cook.
void Save(UBlueprint* Blueprint)
{
    FKismetEditorUtilities::CompileBlueprint(Blueprint);
    checkf(Blueprint->Status != BS_Error, TEXT("Blueprint compilation failed: %s"), *Blueprint->GetName());
    auto* Package = Blueprint->GetOutermost();
    const auto Path = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
    check(UPackage::SavePackage(Package, Blueprint, RF_Public | RF_Standalone, *Path, GError,
        nullptr, false, true, SAVE_NoError));
}

// Use only cooked registry entries owned by this Pak.
bool FilterRegistry(const FString& Input, const FString& Output)
{
    TUniquePtr<FArchive> Source(IFileManager::Get().CreateFileReader(*Input));
    FAssetRegistryState Registry;
    if (!Source || !Registry.Load(*Source)) { return false; }
    TSet<FName> Packages{ FName(*(FString(Mount) + Init)), FName(*(FString(Mount) + Receipt)) };
    FAssetRegistrySerializationOptions Options;
    Options.bSerializeAssetRegistry = true;
    Options.bSerializePackageData = true;
    Registry.PruneAssetData(Packages, {}, Options);
    TUniquePtr<FArchive> Destination(IFileManager::Get().CreateFileWriter(*Output));
    return Destination && Registry.GetNumAssets() >= Packages.Num() && Registry.Save(*Destination, Options);
}

// Use the local mission clock and the engine's synchronized server clock in each receipt.
struct FProbe
{
    UEdGraph* Graph;
    UClass* ReceiptClass;
    UEdGraphPin* LocalTime;
    UEdGraphPin* ServerTime;
};

// Convert seconds to an invariant string for comparison outside the game.
UEdGraphPin* Float(UEdGraph* Graph, UEdGraphPin* Value)
{
    return Convert(Graph, TEXT("Conv_FloatToString"), TEXT("InFloat"), Value);
}

// Persist both time bases, an instance identifier and the remaining row fields.
UEdGraphPin* Record(const FProbe& Probe, UEdGraphPin* Exec, const TCHAR* Phase,
    std::initializer_list<UEdGraphPin*> Values)
{
    auto* Graph = Probe.Graph;
    auto* Row = Join(Graph, nullptr, Float(Graph, Probe.LocalTime), Phase);
    Row = Field(Graph, Row, Float(Graph, Probe.ServerTime));
    for (auto* Value : Values) { Row = Field(Graph, Row, Value); }
    auto* Trace = Read(Graph, TEXT("Trace"));
    auto* Previous = Read(Graph, TEXT("Rows"), Probe.ReceiptClass, Trace);
    Row = Join(Graph, Join(Graph, Previous, Row), nullptr, TEXT("\n"));
    return Set(Graph, Exec, TEXT("Rows"), Row, Probe.ReceiptClass, Trace);
}

// Read the stock actor name, which encodes the actual Blueprint class.
UEdGraphPin* Name(UEdGraph* Graph, UEdGraphPin* Actor)
{
    auto* Name = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("GetObjectName"));
    Wire(Actor, Name, TEXT("Object"));
    return Out(Name);
}

// Serialize a stock location without changing it.
UEdGraphPin* Position(UEdGraph* Graph, UEdGraphPin* Vector)
{
    return Convert(Graph, TEXT("Conv_VectorToString"), TEXT("InVec"), Vector);
}

// Count the actual network player states in the local game state.
UEdGraphPin* Players(UEdGraph* Graph, UEdGraphPin* GameState)
{
    auto* Length = Node<UK2Node_CallArrayFunction>(Graph);
    Length->SetFromFunction(UKismetArrayLibrary::StaticClass()->FindFunctionByName(TEXT("Array_Length")));
    Length->AllocateDefaultPins();
    Wire(Read(Graph, TEXT("PlayerArray"), AGameStateBase::StaticClass(), GameState), Length, TEXT("TargetArray"));
    return Out(Length);
}

// Store the cumulative probe receipt only when at least one row changed.
void Flush(const FProbe& Probe, UEdGraphPin* Exec)
{
    auto* Graph = Probe.Graph;
    auto* Trace = Read(Graph, TEXT("Trace"));
    auto* Rows = Read(Graph, TEXT("Rows"), Probe.ReceiptClass, Trace);
    auto* Length = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("Len"));
    Wire(Rows, Length, TEXT("S"));
    auto* Changed = Branch(Graph, Exec, Math(Graph, TEXT("NotEqual_IntInt"), Out(Length), Read(Graph, TEXT("SavedLength"))));
    auto* Write = Call(Graph, UGameplayStatics::StaticClass(), TEXT("SaveGameToSlot"), Pin(Changed, TEXT("then")));
    Wire(Trace, Write, TEXT("SaveGameObject"));
    Pin(Write, TEXT("SlotName"))->DefaultValue = TraceSlot;
    auto* Success = Branch(Graph, Pin(Write, TEXT("then")), Out(Write));
    Set(Graph, Pin(Success, TEXT("then")), TEXT("SavedLength"), Out(Length));
}

// Fetch a marker already assigned to this specific instance.
UEdGraphPin* Marker(UEdGraph* Graph, UEdGraphPin* Pod)
{
    auto* Find = Call(Graph, UBlueprintMapLibrary::StaticClass(), TEXT("Map_Find"));
    Wire(Read(Graph, TEXT("Markers")), Find, TEXT("TargetMap"));
    Wire(Pod, Find, TEXT("Key"));
    return Pin(Find, TEXT("Value"));
}

// Add or remove one association without affecting any stock actor.
UEdGraphPin* EditMarker(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Pod, UEdGraphPin* Text = nullptr)
{
    auto* Edit = Call(Graph, UBlueprintMapLibrary::StaticClass(), Text ? TEXT("Map_Add") : TEXT("Map_Remove"), Exec);
    Wire(Read(Graph, TEXT("Markers")), Edit, TEXT("TargetMap"));
    Wire(Pod, Edit, TEXT("Key"));
    if (Text) { Wire(Text, Edit, TEXT("Value")); }
    return Pin(Edit, TEXT("then"));
}

// Test a stock enum without depending on the localized display label.
UEdGraphPin* StateIs(UEdGraph* Graph, UEdGraphPin* State, ERessuplyPodState Target)
{
    auto* Compare = Node<UK2Node_EnumEquality>(Graph);
    Compare->AllocateDefaultPins();
    Wire(State, Compare, TEXT("A"));
    Pin(Compare, TEXT("B"))->DefaultValue = StaticEnum<ERessuplyPodState>()->GetNameByValue(int64(Target)).ToString();
    return Out(Compare);
}

// Read the time range of a valid stock curve.
UEdGraphPin* CurveEnd(UEdGraph* Graph, UEdGraphPin* Start, UEdGraphPin* Curve)
{
    auto* SequenceNode = Sequence(Graph, Start);
    auto* Zero = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("MakeLiteralFloat"));
    auto* Reset = Set(Graph, Pin(SequenceNode, TEXT("then_0")), TEXT("CurveMaximum"), Out(Zero));
    auto* Present = Branch(Graph, Reset, Valid(Graph, Curve));
    auto* Range = Call(Graph, UCurveBase::StaticClass(), TEXT("GetTimeRange"), nullptr, Curve);
    auto* Exec = Pin(Present, TEXT("then"));
    if (Range->FindPin(TEXT("execute")))
    {
        Wire(Exec, Range, TEXT("execute"));
        Exec = Pin(Range, TEXT("then"));
    }
    Set(Graph, Exec, TEXT("CurveMaximum"), Pin(Range, TEXT("MaxTime")));
    return Pin(SequenceNode, TEXT("then_1"));
}

// Keep the first falling sample for each pod so network corrections average out over the flight.
UEdGraphPin* SaveFlightSample(const FProbe& Probe, UEdGraphPin* Exec, UEdGraphPin* Pod, UEdGraphPin* Falling,
    UEdGraphPin* Progress, UK2Node_CallFunction*& FirstSample)
{
    auto* Graph = Probe.Graph;
    auto* Samples = Read(Graph, TEXT("FlightSamples"));
    FirstSample = Call(Graph, UBlueprintMapLibrary::StaticClass(), TEXT("Map_Find"));
    Wire(Samples, FirstSample, TEXT("TargetMap"));
    Wire(Pod, FirstSample, TEXT("Key"));
    auto* Run = Sequence(Graph, Exec);
    auto* NotFound = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("Not_PreBool"));
    Wire(Out(FirstSample), NotFound, TEXT("A"));
    auto* Missing = Branch(Graph, Pin(Run, TEXT("then_0")), Math(Graph, TEXT("BooleanAND"), Falling, Out(NotFound)));
    auto* Sample = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeVector"));
    Wire(Probe.LocalTime, Sample, TEXT("X"));
    Wire(Progress, Sample, TEXT("Y"));
    auto* SaveSample = Call(Graph, UBlueprintMapLibrary::StaticClass(), TEXT("Map_Add"), Pin(Missing, TEXT("then")));
    Wire(Samples, SaveSample, TEXT("TargetMap"));
    Wire(Pod, SaveSample, TEXT("Key"));
    Wire(Out(Sample), SaveSample, TEXT("Value"));
    return Pin(Run, TEXT("then_1"));
}

// Render a passive, nonreplicated text actor at the pod's stock destination.
void Draw(const FProbe& Probe, UEdGraphPin* Exec, UEdGraphPin* Pod, UEdGraphPin* Target, UEdGraphPin* Label)
{
    auto* Graph = Probe.Graph;
    auto* Offset = Math(Graph, TEXT("Add_VectorVector"), Target, nullptr, MarkerHeight);
    auto* Run = Sequence(Graph, Exec);
    auto* Existing = Branch(Graph, Pin(Run, TEXT("then_0")), Valid(Graph, Marker(Graph, Pod)));
    auto* Transform = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("MakeTransform"));
    Wire(Offset, Transform, TEXT("Location"));
    auto* Spawn = Node<UK2Node_SpawnActorFromClass>(Graph);
    Spawn->AllocateDefaultPins();
    ClassPin(Spawn, TEXT("Class"), ATextRenderActor::StaticClass());
    Pin(Spawn, TEXT("CollisionHandlingOverride"))->DefaultValue = TEXT("AlwaysSpawn");
    Wire(Out(Transform), Spawn, TEXT("SpawnTransform"));
    Wire(Pin(Existing, TEXT("else")), Spawn, TEXT("execute"));
    EditMarker(Graph, Pin(Spawn, TEXT("then")), Pod, Out(Spawn));

    auto* TextActor = Marker(Graph, Pod);
    auto* Camera = Out(Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetPlayerCameraManager")));
    auto* Ready = Branch(Graph, Pin(Run, TEXT("then_1")), Math(Graph, TEXT("BooleanAND"), Valid(Graph, TextActor), Valid(Graph, Camera)));
    auto* CameraAt = Out(Call(Graph, APlayerCameraManager::StaticClass(), TEXT("GetCameraLocation"), nullptr, Camera));
    auto* Look = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("FindLookAtRotation"));
    Wire(Offset, Look, TEXT("Start"));
    Wire(CameraAt, Look, TEXT("Target"));
    auto* Move = Call(Graph, AActor::StaticClass(), TEXT("K2_SetActorLocationAndRotation"), Pin(Ready, TEXT("then")), TextActor);
    Wire(Offset, Move, TEXT("NewLocation"));
    Wire(Out(Look), Move, TEXT("NewRotation"));

    auto* GetComponent = Call(Graph, AActor::StaticClass(), TEXT("GetComponentByClass"), nullptr, TextActor);
    ClassPin(GetComponent, TEXT("ComponentClass"), UTextRenderComponent::StaticClass());
    auto* Component = CastTo(Graph, Out(GetComponent), UTextRenderComponent::StaticClass());
    auto* Size = Call(Graph, UTextRenderComponent::StaticClass(), TEXT("SetWorldSize"), Pin(Move, TEXT("then")), Component);
    Pin(Size, TEXT("Value"))->DefaultValue = TEXT("34.0"); // Readable at the usual beacon viewing distance.
    auto* Align = Call(Graph, UTextRenderComponent::StaticClass(), TEXT("SetHorizontalAlignment"), Pin(Size, TEXT("then")), Component);
    Pin(Align, TEXT("Value"))->DefaultValue = TEXT("EHTA_Center");
    auto* InText = Call(Graph, UKismetTextLibrary::StaticClass(), TEXT("Conv_StringToText"));
    Wire(Label, InText, TEXT("InString"));
    auto* SetLabel = Call(Graph, UTextRenderComponent::StaticClass(), TEXT("K2_SetText"), Pin(Align, TEXT("then")), Component);
    Wire(Out(InText), SetLabel, TEXT("Value"));
    auto* Expire = Call(Graph, AActor::StaticClass(), TEXT("SetLifeSpan"), Pin(SetLabel, TEXT("then")), TextActor);
    Pin(Expire, TEXT("InLifespan"))->DefaultValue = TEXT("0.6"); // Also retire markers whose pod disappears.
    // Read the actual component and transform back so the Shipping receipt covers the draw path.
    auto* Printed = Call(Graph, UKismetTextLibrary::StaticClass(), TEXT("Conv_TextToString"));
    Wire(Read(Graph, TEXT("Text"), UTextRenderComponent::StaticClass(), Component), Printed, TEXT("InText"));
    auto* WorldLocation = Out(Call(Graph, AActor::StaticClass(), TEXT("K2_GetActorLocation"), nullptr, TextActor));
    Record(Probe, Pin(Expire, TEXT("then")), TEXT("MARKER|"), { Name(Graph, Pod), Position(Graph, WorldLocation), Out(Printed) });
}

// Sample both waiting and falling pods and record their first terminal state.
UEdGraphPin* SamplePods(const FProbe& Probe, UEdGraphPin* Exec)
{
    auto* Graph = Probe.Graph;
    auto* Loop = Actors(Graph, Exec, ARessuplyPod::StaticClass());
    auto* Pod = CastTo(Graph, Pin(Loop, TEXT("Array Element")), ARessuplyPod::StaticClass());
    auto* Stock = ARessuplyPod::StaticClass();
    auto* State = Read(Graph, TEXT("State"), Stock, Pod);
    auto* Waiting = StateIs(Graph, State, ERessuplyPodState::ReadyToDrop);
    auto* Falling = StateIs(Graph, State, ERessuplyPodState::Dropping);
    auto* Active = Math(Graph, TEXT("BooleanOR"), Waiting, Falling);
    auto* Known = Valid(Graph, Marker(Graph, Pod));
    auto* Tracked = Branch(Graph, Pin(Loop, TEXT("LoopBody")), Math(Graph, TEXT("BooleanOR"), Active, Known));
    auto* Ready = CurveEnd(Graph, Pin(Tracked, TEXT("then")), Read(Graph, TEXT("DropCurve"), Stock, Pod));
    auto* Phase = Node<UK2Node_GetEnumeratorNameAsString>(Graph);
    Phase->AllocateDefaultPins();
    Wire(State, Phase, TEXT("Enumerator"));
    auto* Target = Read(Graph, TEXT("TargetLocation"), Stock, Pod);
    auto* Actual = Out(Call(Graph, AActor::StaticClass(), TEXT("K2_GetActorLocation"), nullptr, Pod));
    auto* Duration = Read(Graph, TEXT("TargetDropTime"), Stock, Pod);
    auto* Progress = Read(Graph, TEXT("ServerDropProgress"), Stock, Pod);
    auto* End = Read(Graph, TEXT("CurveMaximum"));
    auto* Delay = Read(Graph, TEXT("DropDelay"), Stock, Pod);

    UK2Node_CallFunction* FirstSample = nullptr;
    auto* Sampled = SaveFlightSample(Probe, Ready, Pod, Falling, Progress, FirstSample);
    auto* Baseline = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("BreakVector"));
    Wire(Pin(FirstSample, TEXT("Value")), Baseline, TEXT("InVec"));
    auto* Elapsed = Math(Graph, TEXT("Subtract_FloatFloat"), Probe.LocalTime, Pin(Baseline, TEXT("X")));
    auto* Advance = Math(Graph, TEXT("Subtract_FloatFloat"), Progress, Pin(Baseline, TEXT("Y")));
    auto* MeasuredRate = Math(Graph, TEXT("Divide_FloatFloat"), Advance, Math(Graph, TEXT("FMax"), Elapsed, nullptr, PollPeriod));
    auto* Moving = Math(Graph, TEXT("Greater_FloatFloat"), MeasuredRate, nullptr, TEXT("0.0"));
    auto* SampleWindow = Math(Graph, TEXT("GreaterEqual_FloatFloat"), Elapsed, nullptr, RateSampleWindow);
    auto* HasRate = Math(Graph, TEXT("BooleanAND"), Out(FirstSample), Math(Graph, TEXT("BooleanAND"), SampleWindow, Moving));
    auto* ReadyToShow = Math(Graph, TEXT("BooleanAND"), Math(Graph, TEXT("BooleanAND"), Falling, HasRate),
        Math(Graph, TEXT("Greater_FloatFloat"), End, nullptr, TEXT("0.0")));

    // Convert progress units to seconds at the observed rate. An explicitly shorter duration can cap the curve.
    auto* NearNominal = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("NearlyEqual_FloatFloat"));
    Wire(MeasuredRate, NearNominal, TEXT("A"));
    Pin(NearNominal, TEXT("B"))->DefaultValue = TEXT("1.0");
    Pin(NearNominal, TEXT("ErrorTolerance"))->DefaultValue = NominalRateTolerance;
    auto* WarmingUp = Math(Graph, TEXT("Less_FloatFloat"), Elapsed, nullptr, RateWarmupTime);
    auto* UseNominal = Math(Graph, TEXT("BooleanAND"), WarmingUp, Out(NearNominal));
    auto* UseMeasured = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("Not_PreBool"));
    Wire(UseNominal, UseMeasured, TEXT("A"));
    auto* RateOrOne = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectFloat"));
    Wire(Math(Graph, TEXT("BooleanAND"), Moving, Out(UseMeasured)), RateOrOne, TEXT("bPickA"));
    Wire(MeasuredRate, RateOrOne, TEXT("A"));
    Pin(RateOrOne, TEXT("B"))->DefaultValue = TEXT("1.0");
    auto* Shorter = Math(Graph, TEXT("BooleanAND"), Math(Graph, TEXT("Greater_FloatFloat"), Duration, nullptr, TEXT("0.0")),
        Math(Graph, TEXT("Less_FloatFloat"), Duration, End));
    auto* Finish = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectFloat"));
    Wire(Shorter, Finish, TEXT("bPickA"));
    Wire(Math(Graph, TEXT("FMin"), End, Math(Graph, TEXT("Multiply_FloatFloat"), Duration, Out(RateOrOne))), Finish, TEXT("A"));
    Wire(End, Finish, TEXT("B"));
    auto* Remaining = Math(Graph, TEXT("Divide_FloatFloat"), Math(Graph, TEXT("Subtract_FloatFloat"), Out(Finish), Progress), Out(RateOrOne));
    auto* Seconds = Math(Graph, TEXT("FMax"), Remaining, nullptr, TEXT("1.0"));
    auto* Number = Convert(Graph, TEXT("Conv_IntToString"), TEXT("InInt"), Math(Graph, TEXT("FCeil"), Seconds));
    auto* Label = Call(Graph, UKismetMathLibrary::StaticClass(), TEXT("SelectString"));
    Wire(Join(Graph, Number, nullptr, TEXT(" s")), Label, TEXT("A"));
    Pin(Label, TEXT("B"))->DefaultValue = TEXT("--");
    Wire(ReadyToShow, Label, TEXT("bPickA"));

    auto* Recorded = Record(Probe, Sampled, TEXT("POD|"),
        { Name(Graph, Pod), Out(Phase), Position(Graph, Target), Position(Graph, Actual), Float(Graph, Duration),
          Float(Graph, Progress), Float(Graph, End), Float(Graph, Delay), Out(Label), Float(Graph, MeasuredRate) });
    auto* StillInFlight = Branch(Graph, Recorded, Active);
    auto* TargetReady = Math(Graph, TEXT("NotEqual_VectorVector"), Target, nullptr, TEXT("0.0,0.0,0.0"));
    auto* HasTarget = Branch(Graph, Pin(StillInFlight, TEXT("then")), TargetReady);
    Draw(Probe, Pin(HasTarget, TEXT("then")), Pod, Target, Out(Label));
    auto* Destroy = Branch(Graph, Pin(StillInFlight, TEXT("else")), Known);
    auto* RemoveActor = Call(Graph, AActor::StaticClass(), TEXT("K2_DestroyActor"), Pin(Destroy, TEXT("then")), Marker(Graph, Pod));
    auto* Removed = EditMarker(Graph, Pin(RemoveActor, TEXT("then")), Pod);
    auto* ClearSample = Call(Graph, UBlueprintMapLibrary::StaticClass(), TEXT("Map_Remove"), Removed);
    Wire(Read(Graph, TEXT("FlightSamples")), ClearSample, TEXT("TargetMap"));
    Wire(Pod, ClearSample, TEXT("Key"));
    return Pin(Loop, TEXT("Completed"));
}

// Sample the actual local beacon independently, including its time to live and location.
UEdGraphPin* SampleBeacons(const FProbe& Probe, UEdGraphPin* Exec, UClass* Beacon, bool bHasTimeToLive)
{
    auto* Graph = Probe.Graph;
    auto* Loop = Actors(Graph, Exec, Beacon);
    auto* Actor = CastTo(Graph, Pin(Loop, TEXT("Array Element")), Beacon);
    auto* At = Out(Call(Graph, AActor::StaticClass(), TEXT("K2_GetActorLocation"), nullptr, Actor));
    auto* Age = Out(Call(Graph, AActor::StaticClass(), TEXT("GetGameTimeSinceCreation"), nullptr, Actor));
    auto* LifeSpan = Out(Call(Graph, AActor::StaticClass(), TEXT("GetLifeSpan"), nullptr, Actor));
    auto* TimeToLive = bHasTimeToLive
        ? Read(Graph, TEXT("TimeToLive"), Beacon, Actor)
        : Out(Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("MakeLiteralFloat")));
    Record(Probe, Pin(Loop, TEXT("LoopBody")), TEXT("BEACON|"),
        { Name(Graph, Actor), Position(Graph, At), Float(Graph, Age), Float(Graph, LifeSpan), Float(Graph, TimeToLive) });
    return Pin(Loop, TEXT("Completed"));
}

// Set up one local poller on every copy where the loader initializes the mission Pak.
UBlueprint* Generate()
{
    auto* Beacon = Make(AActor::StaticClass(), BeaconPackage, BeaconName);
    Member(Beacon, TEXT("TimeToLive"), UEdGraphSchema_K2::PC_Float);
    Save(Beacon);
    auto* FuelBeacon = Make(AActor::StaticClass(), FuelBeaconPackage, FuelBeaconName);
    Save(FuelBeacon);
    auto* Trace = Make(USaveGame::StaticClass(), FString(Mount) + Receipt, Receipt);
    Member(Trace, TEXT("Rows"), UEdGraphSchema_K2::PC_String);
    Save(Trace);
    auto* Blueprint = Make(AActor::StaticClass(), FString(Mount) + Init, Init);
    Member(Blueprint, TEXT("Trace"), UEdGraphSchema_K2::PC_Object, Trace->GeneratedClass);
    Member(Blueprint, TEXT("SavedLength"), UEdGraphSchema_K2::PC_Int);
    Member(Blueprint, TEXT("CurveMaximum"), UEdGraphSchema_K2::PC_Float);
    FEdGraphPinType Map;
    Map.PinCategory = UEdGraphSchema_K2::PC_Object;
    Map.PinSubCategoryObject = AActor::StaticClass();
    Map.ContainerType = EPinContainerType::Map;
    Map.PinValueType.TerminalCategory = UEdGraphSchema_K2::PC_Object;
    Map.PinValueType.TerminalSubCategoryObject = AActor::StaticClass();
    check(FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("Markers"), Map));
    Map.PinValueType.TerminalCategory = UEdGraphSchema_K2::PC_Struct;
    Map.PinValueType.TerminalSubCategoryObject = TBaseStructure<FVector>::Get();
    check(FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("FlightSamples"), Map));
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);

    auto* Graph = Blueprint->UbergraphPages[0];
    auto* Poll = Custom(Graph, TEXT("PollLanding"));
    auto* Begin = Node<UK2Node_Event>(Graph);
    Begin->EventReference.SetExternalMember(TEXT("ReceiveBeginPlay"), AActor::StaticClass());
    Begin->bOverrideFunction = true;
    Begin->AllocateDefaultPins();
    auto* NewReceipt = Call(Graph, UGameplayStatics::StaticClass(), TEXT("CreateSaveGameObject"), Pin(Begin, TEXT("then")));
    ClassPin(NewReceipt, TEXT("SaveGameClass"), Trace->GeneratedClass);
    auto* Start = Set(Graph, Pin(NewReceipt, TEXT("then")), TEXT("Trace"), Out(NewReceipt));
    auto* Self = Node<UK2Node_Self>(Graph);
    Self->AllocateDefaultPins();
    auto* Timer = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("K2_SetTimer"), Start);
    Wire(Pin(Self, TEXT("self")), Timer, TEXT("Object"));
    Pin(Timer, TEXT("FunctionName"))->DefaultValue = TEXT("PollLanding");
    Pin(Timer, TEXT("Time"))->DefaultValue = PollPeriod;
    Pin(Timer, TEXT("bLooping"))->DefaultValue = TEXT("true");

    auto* GameState = Out(Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetGameState")));
    auto* GameReady = Branch(Graph, Pin(Poll, TEXT("then")), Valid(Graph, GameState));
    FProbe Probe{ Graph, Trace->GeneratedClass,
        Out(Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("GetGameTimeInSeconds"))),
        Out(Call(Graph, AGameStateBase::StaticClass(), TEXT("GetServerWorldTimeSeconds"), nullptr, GameState)) };
    auto* Once = Branch(Graph, Pin(GameReady, TEXT("then")),
        Math(Graph, TEXT("EqualEqual_IntInt"), Read(Graph, TEXT("SavedLength")), nullptr, TEXT("0")));
    auto* IsServer = Out(Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("IsServer")));
    auto* Hello = Record(Probe, Pin(Once, TEXT("then")), TEXT("INIT|"),
        { Convert(Graph, TEXT("Conv_BoolToString"), TEXT("InBool"), IsServer),
          Convert(Graph, TEXT("Conv_IntToString"), TEXT("InInt"), Players(Graph, GameState)) });
    Flush(Probe, Hello);
    auto* Pods = SamplePods(Probe, Pin(Once, TEXT("else")));
    auto* Beacons = SampleBeacons(Probe, Pods, Beacon->GeneratedClass, true);
    Flush(Probe, SampleBeacons(Probe, Beacons, FuelBeacon->GeneratedClass, false));
    Save(Blueprint);
    return Blueprint;
}

#include "LandingFixture.inl"
}

// Configure UBT and the editor to load the stock FSD-shaped fixtures.
ULandingAuthorCommandlet::ULandingAuthorCommandlet()
{
    IsClient = false;
    IsServer = false;
    IsEditor = true;
    LogToConsole = true;
}

// Generate the assets or write the filtered cooked registry.
int32 ULandingAuthorCommandlet::Main(const FString& Params)
{
    FString Input;
    FString Output;
    if (FParse::Value(*Params, TEXT("RegistryInput="), Input) && FParse::Value(*Params, TEXT("RegistryOutput="), Output))
    {
        return FilterRegistry(Input, Output) ? 0 : 1;
    }
    auto* Blueprint = Generate();
    if (FParse::Param(*Params, TEXT("Fixture")))
    {
        const bool bFixtureHost = FParse::Param(*Params, TEXT("FixtureHost"));
        GenerateFixture(bFixtureHost ? nullptr : Blueprint->GeneratedClass);
    }
    UE_LOG(LogTemp, Display, TEXT("PLC_GENERATED"));
    return 0;
}
