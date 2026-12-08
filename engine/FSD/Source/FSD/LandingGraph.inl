// Build ordinary Blueprint nodes with required pins and schema-checked links.

// Allocate a node in the generated event graph.
template<class T>
T* Node(UEdGraph* Graph)
{
    auto* Result = NewObject<T>(Graph);
    Graph->AddNode(Result, false, false);
    Result->CreateNewGuid();
    Result->NodePosX = (Graph->Nodes.Num() % 10) * 320;
    Result->NodePosY = (Graph->Nodes.Num() / 10) * 240;
    return Result;
}

// Report the available pins when an engine signature differs from the authoring graph.
UEdGraphPin* Pin(UEdGraphNode* Node, const TCHAR* Name)
{
    auto* Result = Node->FindPin(FName(Name));
    if (!Result)
    {
        TArray<FString> Names;
        for (const auto* Entry : Node->Pins) { Names.Add(Entry->PinName.ToString()); }
        UE_LOG(LogTemp, Fatal, TEXT("%s has no %s pin (%s)"), *Node->GetNodeTitle(ENodeTitleType::ListView).ToString(),
            Name, *FString::Join(Names, TEXT(", ")));
    }
    return Result;
}

// Let the Blueprint schema specialize wildcard collections and insert implicit casts.
void Wire(UEdGraphPin* Output, UEdGraphPin* Input)
{
    checkf(GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(Output, Input),
        TEXT("Cannot connect %s.%s to %s.%s"), *Output->GetOwningNode()->GetName(),
        *Output->PinName.ToString(), *Input->GetOwningNode()->GetName(), *Input->PinName.ToString());
}

// Connect an output to a named input.
void Wire(UEdGraphPin* Output, UEdGraphNode* Target, const TCHAR* Name)
{
    Wire(Output, Pin(Target, Name));
}

// Instantiate a stock Blueprint function, with an optional execution link or receiver.
UK2Node_CallFunction* Call(UEdGraph* Graph, UClass* Owner, const TCHAR* Name,
    UEdGraphPin* Exec = nullptr, UEdGraphPin* Target = nullptr)
{
    const auto* Function = Owner->FindFunctionByName(FName(Name));
    checkf(Function, TEXT("Missing %s.%s"), *Owner->GetName(), Name);
    auto* Result = Node<UK2Node_CallFunction>(Graph);
    Result->SetFromFunction(Function);
    Result->AllocateDefaultPins();
    if (Exec) { Wire(Exec, Result, TEXT("execute")); }
    if (Target) { Wire(Target, Result, TEXT("self")); }
    return Result;
}

// Read the result of a stock Blueprint function.
UEdGraphPin* Out(UEdGraphNode* Function)
{
    return Pin(Function, TEXT("ReturnValue"));
}

// Read or write a member using the stock owner's reflected name, or the current Blueprint.
template<class T>
T* Variable(UEdGraph* Graph, const TCHAR* Name, UClass* Owner, UEdGraphPin* Target)
{
    auto* Result = Node<T>(Graph);
    if (Owner) { Result->VariableReference.SetExternalMember(FName(Name), Owner); }
    else { Result->VariableReference.SetSelfMember(FName(Name)); }
    Result->AllocateDefaultPins();
    if (Target) { Wire(Target, Result, TEXT("self")); }
    return Result;
}

// Get a reflected field.
UEdGraphPin* Read(UEdGraph* Graph, const TCHAR* Name, UClass* Owner = nullptr, UEdGraphPin* Target = nullptr)
{
    return Pin(Variable<UK2Node_VariableGet>(Graph, Name, Owner, Target), Name);
}

// Set a field and continue along the resulting execution path.
UEdGraphPin* Set(UEdGraph* Graph, UEdGraphPin* Exec, const TCHAR* Name, UEdGraphPin* Value,
    UClass* Owner = nullptr, UEdGraphPin* Target = nullptr)
{
    auto* Result = Variable<UK2Node_VariableSet>(Graph, Name, Owner, Target);
    Wire(Value, Result, Name);
    Wire(Exec, Result, TEXT("execute"));
    return Pin(Result, TEXT("then"));
}

// Add a Blueprint variable with a specific Unreal pin type.
void Member(UBlueprint* Blueprint, const TCHAR* Name, FName Category, UClass* Class = nullptr)
{
    FEdGraphPinType Type;
    Type.PinCategory = Category;
    Type.PinSubCategoryObject = Class;
    check(FBlueprintEditorUtils::AddMemberVariable(Blueprint, FName(Name), Type));
}

// Use the Blueprint schema to validate reflected class literals.
void ClassPin(UEdGraphNode* Node, const TCHAR* Name, UClass* Class)
{
    GetDefault<UEdGraphSchema_K2>()->TrySetDefaultObject(*Pin(Node, Name), Class);
}

// Guard a graph operation with a Blueprint branch.
UK2Node_IfThenElse* Branch(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Condition)
{
    auto* Result = Node<UK2Node_IfThenElse>(Graph);
    Result->AllocateDefaultPins();
    Wire(Exec, Result, TEXT("execute"));
    Wire(Condition, Result, TEXT("Condition"));
    return Result;
}

// Apply an engine arithmetic or Boolean operator.
UEdGraphPin* Math(UEdGraph* Graph, const TCHAR* Function, UEdGraphPin* A, UEdGraphPin* B = nullptr,
    const TCHAR* DefaultB = nullptr)
{
    auto* Result = Call(Graph, UKismetMathLibrary::StaticClass(), Function);
    Wire(A, Result, TEXT("A"));
    if (B) { Wire(B, Result, TEXT("B")); }
    if (DefaultB) { Pin(Result, TEXT("B"))->DefaultValue = DefaultB; }
    return Out(Result);
}

// Validate a UObject before reading it or updating its component.
UEdGraphPin* Valid(UEdGraph* Graph, UEdGraphPin* Object)
{
    auto* Result = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("IsValid"));
    Wire(Object, Result, TEXT("Object"));
    return Out(Result);
}

// Convert an object pin to its known runtime type without introducing a new class.
UEdGraphPin* CastTo(UEdGraph* Graph, UEdGraphPin* Source, UClass* Class)
{
    auto* Result = Node<UK2Node_DynamicCast>(Graph);
    Result->TargetType = Class;
    Result->SetPurity(true);
    Result->AllocateDefaultPins();
    Wire(Source, Result->GetCastSourcePin());
    return Result->GetCastResultPin();
}

// Expand the engine's typed iteration macro for the supplied array.
UK2Node_MacroInstance* ForEach(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Array)
{
    auto* Library = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
    check(Library);
    auto** Loop = Library->MacroGraphs.FindByPredicate([](UEdGraph* Item) { return Item->GetFName() == TEXT("ForEachLoop"); });
    check(Loop);
    auto* Result = Node<UK2Node_MacroInstance>(Graph);
    Result->SetMacroGraph(*Loop);
    Result->AllocateDefaultPins();
    Wire(Exec, Result, TEXT("Exec"));
    Wire(Array, Result, TEXT("Array"));
    return Result;
}

// Iterate over the engine's registered instances of the requested class.
UK2Node_MacroInstance* Actors(UEdGraph* Graph, UEdGraphPin* Exec, UClass* Class)
{
    auto* Get = Call(Graph, UGameplayStatics::StaticClass(), TEXT("GetAllActorsOfClass"), Exec);
    ClassPin(Get, TEXT("ActorClass"), Class);
    return ForEach(Graph, Pin(Get, TEXT("then")), Pin(Get, TEXT("OutActors")));
}

// Add an event on the loader's mission actor.
UK2Node_CustomEvent* Custom(UEdGraph* Graph, const TCHAR* Name)
{
    auto* Result = Node<UK2Node_CustomEvent>(Graph);
    Result->CustomFunctionName = FName(Name);
    Result->AllocateDefaultPins();
    return Result;
}

// Execute independent paths in order, including paths that branch or loop.
UK2Node_ExecutionSequence* Sequence(UEdGraph* Graph, UEdGraphPin* Exec)
{
    auto* Result = Node<UK2Node_ExecutionSequence>(Graph);
    Result->AllocateDefaultPins();
    Wire(Exec, Result, TEXT("execute"));
    return Result;
}

// Serialize a field with a standard Blueprint conversion.
UEdGraphPin* Convert(UEdGraph* Graph, const TCHAR* Function, const TCHAR* Input, UEdGraphPin* Value)
{
    auto* Result = Call(Graph, UKismetStringLibrary::StaticClass(), Function);
    Wire(Value, Result, Input);
    return Out(Result);
}

// Append a literal or a field to a stable, delimited receipt row.
UEdGraphPin* Join(UEdGraph* Graph, UEdGraphPin* A, UEdGraphPin* B, const TCHAR* Literal = nullptr)
{
    auto* Result = Call(Graph, UKismetStringLibrary::StaticClass(), TEXT("Concat_StrStr"));
    if (A) { Wire(A, Result, TEXT("A")); }
    else { Pin(Result, TEXT("A"))->DefaultValue = Literal; }
    if (B) { Wire(B, Result, TEXT("B")); }
    else { Pin(Result, TEXT("B"))->DefaultValue = Literal; }
    return Out(Result);
}

// Insert one delimiter between fields.
UEdGraphPin* Field(UEdGraph* Graph, UEdGraphPin* Row, UEdGraphPin* Value)
{
    return Join(Graph, Join(Graph, Row, nullptr, TEXT("|")), Value);
}
