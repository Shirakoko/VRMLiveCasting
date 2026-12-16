#include "StudioMode.h"
#include "LiveAnim.h"
#include "LoaderBPFunctionLibrary.h"
#include "VrmAssetListObject.h"
#include "VrmMetaObject.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/GameViewportClient.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Widgets/SWindow.h"
#include "ImageUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Animation/MorphTarget.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Serialization/JsonSerializer.h"

AStudioMode::AStudioMode()
{
    DefaultPawnClass=nullptr;
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.bStartWithTickEnabled=true;
}

void AStudioMode::BeginPlay()
{
    Super::BeginPlay();
    Testing=FParse::Param(FCommandLine::Get(),TEXT("StudioTest"));
    if(!Testing) Opt.Settings(false);
    UWorld* World=GetWorld();
    auto* Player=World->GetFirstPlayerController();
    Player->SetShowMouseCursor(true);
    Player->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
    auto* Stage=World->SpawnActor<AActor>();
    Mesh=NewObject<USkeletalMeshComponent>(Stage);
    Stage->SetRootComponent(Mesh);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Mesh->RegisterComponent();
    Mesh->AddTickPrerequisiteActor(this);
    Screen=NewObject<UTextureRenderTarget2D>(this);
    Screen->InitCustomFormat(1920,1080,PF_B8G8R8A8,false);
    Screen->UpdateResourceImmediate(true);
    Image.SetResourceObject(Screen);
    Image.ImageSize=FVector2D(1920,1080);
    Image.DrawAs=ESlateBrushDrawType::Image;
    Capture=NewObject<USceneCaptureComponent2D>(Stage);
    Capture->TextureTarget=Screen;
    Capture->CaptureSource=SCS_SceneColorHDRNoAlpha;
    Capture->FOVAngle=38;
    Capture->ShowFlags.SetMotionBlur(false);
    Capture->ShowFlags.SetEyeAdaptation(false);
    Capture->ShowFlags.SetFog(false);
    Capture->ShowFlags.SetBloom(false);
    Capture->PostProcessSettings.bOverride_VignetteIntensity=true;
    Capture->PostProcessSettings.VignetteIntensity=0;
    Capture->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    Capture->ShowOnlyComponent(Mesh);
    Capture->RegisterComponent();
    auto* Plane=World->SpawnActor<AStaticMeshActor>();
    Plane->SetMobility(EComponentMobility::Movable);
    Plane->SetActorLocationAndRotation(FVector(-350,0,140),FRotator(90,0,0));
    Plane->SetActorScale3D(FVector(50));
    auto* Wall=Plane->GetStaticMeshComponent();
    Wall->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Plane.Plane")));
    Wall->SetCastShadow(false);
    Capture->ShowOnlyComponent(Wall);
    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Backdrop=Wall->CreateDynamicMaterialInstance(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/M_Chroma.M_Chroma")));
    auto Light=[World](FRotator Direction,float Power){
        auto* Lamp=World->SpawnActor<ADirectionalLight>();
        auto* C=CastChecked<UDirectionalLightComponent>(Lamp->GetLightComponent());
        C->SetMobility(EComponentMobility::Movable);
        C->SetCastShadows(false);
        C->SetIntensity(Power);
        Lamp->SetActorRotation(Direction);
        return C;
    };
    Key=Light(FRotator(-25,165,0),Opt.Light);
    Light(FRotator(12,-130,0),1.15f);
    auto* View=World->GetGameViewport();
    View->AddViewportWidgetContent((Panel=BuildUI()).ToSharedRef());
    FString Path=Opt.File;
    FParse::Value(FCommandLine::Get(),TEXT("Avatar="),Path);
    if(!Path.IsEmpty()) LoadAvatar(Path);
    if(Testing)
    {
        FString Source=TEXT("demo");
        FParse::Value(FCommandLine::Get(),TEXT("TestVideo="),Source);
        Tracker.Start(Source,0);
        ToggleOutput();
    }
}

void AStudioMode::LoadAvatar(const FString& Path)
{
    Message=TEXT("找不到模型，请重新选择");
    if(!FPaths::FileExists(Path)) return;
    Message=TEXT("文件不是有效的 VRM");
    TUniquePtr<FArchive> In(IFileManager::Get().CreateFileReader(*Path));
    if(!In||In->TotalSize()<24||In->TotalSize()>512*1024*1024) return;
    uint32 Magic,Version,Length,JsonLength,Kind;
    *In<<Magic<<Version<<Length<<JsonLength<<Kind;
    if(Magic!=0x46546C67||Version!=2||Length!=In->TotalSize()||Kind!=0x4e4f534a||JsonLength>Length-20) return;
    TArray<uint8> Bytes;
    Bytes.SetNumUninitialized(JsonLength);
    In->Serialize(Bytes.GetData(),JsonLength);
    if(In->IsError()) return;
    In.Reset();
    FUTF8ToTCHAR Json((const ANSICHAR*)Bytes.GetData(),JsonLength);
    TSharedPtr<FJsonObject> Doc;
    const TSharedPtr<FJsonObject>* Extensions=nullptr;
    if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Json.Length(),Json.Get())),Doc)
        ||!Doc||!Doc->TryGetObjectField(TEXT("extensions"),Extensions)
        ||!((*Extensions)->HasField(TEXT("VRMC_vrm"))||(*Extensions)->HasField(TEXT("VRM")))) return;

    auto* Type=LoadClass<UVrmAssetListObject>(nullptr,TEXT("/VRM4U/VrmAssetListObjectBPUE5.VrmAssetListObjectBPUE5_C"));
    if(!Type){Message=TEXT("缺少 VRM4U 材质资源"); return;}
    UVrmAssetListObject* Next=nullptr;
    FImportOptionData Options;
    Options.MaterialType=EVRMImportMaterialType::VRMIMT_MToon;
    Options.bRemoveBlendShapeGroupPrefix=true;
    Options.bGenerateOutlineMaterial=false;
    Message=TEXT("VRM4U 导入失败，请检查模型");
    if(!ULoaderBPFunctionLibrary::LoadVRMFile(NewObject<UVrmAssetListObject>(GetTransientPackage(),Type),Next,Path,Options)
        ||!Next||!Next->SkeletalMesh||!Next->VrmMetaObject) return;
    const auto& Ref=Next->SkeletalMesh->GetRefSkeleton();
    TMap<FName,int32> Bones;
    for(auto& Pair:Next->VrmMetaObject->humanoidBoneTable)
    {
        int32 Index=Ref.FindBoneIndex(FName(Pair.Value));
        if(Index>=0) Bones.Add(FName(Pair.Key),Index);
    }
    if(!Bones.Contains("head")||!Bones.Contains("leftUpperArm")||!Bones.Contains("rightUpperArm"))
    { Message=TEXT("缺少头部或手臂人形骨骼"); return; }
    auto Position=[&](FName Name){
        FTransform X=FTransform::Identity;
        for(int Index=Bones[Name];Index>=0;Index=Ref.GetParentIndex(Index))
            X*=Ref.GetRefBonePose()[Index];
        return X.GetLocation();
    };
    FVector Right=(Position("rightUpperArm")-Position("leftUpperArm")).GetSafeNormal2D();
    FQuat Basis=FRotationMatrix::MakeFromYZ(Right,FVector::UpVector).ToQuat();
    HeadZ=Position("head").Z;
    Size=FMath::Max(HeadZ*1.12f,30.f);
    // VRM4U 20261211 replaces the detected section list with {0}. UE only
    // binds a morph vertex stream on listed sections, which can omit the face.
    const auto* RenderData=Next->SkeletalMesh->GetResourceForRendering();
    if(RenderData&&RenderData->LODRenderData.Num())
    {
        const auto& Sections=RenderData->LODRenderData[0].RenderSections;
        for(UMorphTarget* Morph:Next->SkeletalMesh->GetMorphTargets())
        {
            if(!Morph||Morph->GetMorphLODModels().IsEmpty()) continue;
            auto& LOD=Morph->GetMorphLODModels()[0];
            if(LOD.Vertices.IsEmpty()) continue;
            LOD.SectionIndices.Reset();
            for(int32 i=0;i<Sections.Num();++i)
            {
                const auto& S=Sections[i];
                if(LOD.Vertices.ContainsByPredicate([&](const FMorphTargetDelta& D){
                    return D.SourceIdx>=S.BaseVertexIndex && D.SourceIdx<S.BaseVertexIndex+S.NumVertices;
                })) LOD.SectionIndices.Add(i);
            }
        }
    }
    Mesh->SetAnimInstanceClass(nullptr);
    Mesh->ClearMorphTargets();
    Avatar=Next;
    Mesh->SetSkeletalMesh(Next->SkeletalMesh);
    Mesh->SetWorldRotation(Basis.Inverse());
    Mesh->SetAnimInstanceClass(ULiveAnim::StaticClass());
    auto* Anim=CastChecked<ULiveAnim>(Mesh->GetAnimInstance());
    Anim->Bones=Bones;
    Anim->Meta=Avatar->VrmMetaObject;
    Anim->Basis=Basis;
    Mapping.Reset();
    const TMap<FName,FName> Alias={{"A","aa"},{"I","ih"},{"U","ou"},{"E","ee"},{"O","oh"},
        {"Joy","happy"},{"Sorrow","sad"},{"Fun","relaxed"},{"Blink_L","blinkLeft"},{"Blink_R","blinkRight"}};
    const TSharedPtr<FJsonObject> *Vrm0=nullptr,*Master=nullptr,*Vrm1=nullptr,*Expressions=nullptr,*Presets=nullptr;
    const TArray<TSharedPtr<FJsonValue>>* Legacy=nullptr;
    if((*Extensions)->TryGetObjectField(TEXT("VRM"),Vrm0)&&(*Vrm0)->TryGetObjectField(TEXT("blendShapeMaster"),Master))
        (*Master)->TryGetArrayField(TEXT("blendShapeGroups"),Legacy);
    if((*Extensions)->TryGetObjectField(TEXT("VRMC_vrm"),Vrm1)&&(*Vrm1)->TryGetObjectField(TEXT("expressions"),Expressions))
        (*Expressions)->TryGetObjectField(TEXT("preset"),Presets);
    int32 GroupIndex=0;
    for(auto& Group:Anim->Meta->BlendShapeGroup)
    {
        FName Name(Group.name);
        if(Legacy&&Legacy->IsValidIndex(GroupIndex))
        {
            FString Preset;
            const TSharedPtr<FJsonObject>* Entry=nullptr;
            if((*Legacy)[GroupIndex]->TryGetObject(Entry)&&(*Entry)->TryGetStringField(TEXT("presetName"),Preset)
                &&!Preset.IsEmpty()&&Preset!=TEXT("unknown")) Name=FName(Preset);
        }
        ++GroupIndex;
        if(auto* Standard=Alias.Find(Name)) Name=*Standard;
        const TSharedPtr<FJsonObject>* Preset=nullptr;
        const TArray<TSharedPtr<FJsonValue>>* Binds=nullptr;
        if(Presets&&(*Presets)->TryGetObjectField(Group.name,Preset))
            (*Preset)->TryGetArrayField(TEXT("morphTargetBinds"),Binds);
        int32 Index=0;
        for(auto& Bind:Group.BlendShape)
        {
            double Weight=Bind.weight*.01;
            const TSharedPtr<FJsonObject>* Data=nullptr;
            if(Binds&&Binds->IsValidIndex(Index)&&(*Binds)[Index]->TryGetObject(Data))
                (*Data)->TryGetNumberField(TEXT("weight"),Weight);
            ++Index;
            if(!Bind.morphTargetName.IsEmpty()&&Next->SkeletalMesh->FindMorphTarget(FName(Bind.morphTargetName)))
                Mapping.FindOrAdd(Name).Emplace(FName(Bind.morphTargetName),FMath::Clamp(Weight,0.,1.));
        }
    }
    Message.Empty();
    Opt.File=Path;
    if(!Testing) Opt.Settings(true);
}

void AStudioMode::UpdateAvatar()
{
    if(!Avatar) return;
    CastChecked<ULiveAnim>(Mesh->GetAnimInstance())->Input=Tracker.Pose;
    TMap<FName,float> Weights;
    for(auto& Group:Mapping)
    {
        float W=Tracker.Pose.Shapes.FindRef(Group.Key);
        if(Group.Key=="blink"&&(!Mapping.Contains("blinkLeft")||!Mapping.Contains("blinkRight")))
            W=FMath::Max(Tracker.Pose.Shapes.FindRef("blinkLeft"),Tracker.Pose.Shapes.FindRef("blinkRight"));
        for(auto& Bind:Group.Value) Weights.FindOrAdd(Bind.Key)+=Bind.Value*W;
    }
    for(auto& Pair:Weights) Mesh->SetMorphTarget(Pair.Key,FMath::Clamp(Pair.Value,0.f,1.f));
}

void AStudioMode::Tick(float Dt)
{
    Super::Tick(Dt);
    if(!Capture) return;
    if(auto* PC=GetWorld()->GetFirstPlayerController())
    {
        const FKey Keys[]={EKeys::F1,EKeys::F2,EKeys::F3,EKeys::F4,EKeys::F5};
        const FName Names[]={NAME_None,"happy","angry","sad","surprised"};
        for(int i=0;i<5;i++) if(PC->WasInputKeyJustPressed(Keys[i])) Tracker.Expression=Names[i];
        if(PC->WasInputKeyJustPressed(EKeys::F6)) Tracker.Calibrate();
    }
    FPS=FMath::FInterpTo(FPS,1/FMath::Max(.001f,Dt),Dt,3);
    Tracker.Tick(Dt,Opt);
    if(Testing&&TestTime<5)
    {
        Tracker.Pose.Head=FRotator::ZeroRotator;
        Tracker.Pose.Shapes.Add("aa",1);
        Tracker.Pose.Shapes.Add("blinkLeft",1);
        Tracker.Pose.Shapes.Add("blinkRight",1);
    }
    UpdateAvatar();
    Capture->SetWorldLocationAndRotation(FVector(Size*1.55/FMath::Max(.3f,Opt.Zoom),0,
        HeadZ+Size*(.215-.30/FMath::Max(.3f,Opt.Zoom)+Opt.Height)),FRotator(0,180,0));
    Key->SetIntensity(Opt.Light);
    if(Backdrop) Backdrop->SetVectorParameterValue(TEXT("Chroma"),Opt.Color);
    if(Testing) Diagnostics(Dt);
}

void AStudioMode::Diagnostics(float Dt)
{
    const float Previous=TestTime;
    TestTime+=Dt;
    if(Previous<7&&TestTime>=7&&Avatar)
    {
        auto* Initial=Avatar.Get();
        LoadAvatar(Opt.File+TEXT(".missing"));
        bool Preserved=Initial==Avatar.Get()&&!Message.IsEmpty();
        const FString ReloadPath=Opt.File;
        LoadAvatar(ReloadPath);
        bool Reloaded=Avatar&&Avatar!=Initial&&Message.IsEmpty();
        FFileHelper::SaveStringToFile(FString::Printf(TEXT("preserved=%d reloaded=%d"),Preserved,Reloaded),
            *(FPaths::ProjectSavedDir()/TEXT("Studio-reload.txt")));
    }
    for(int At:{3,6,9})
    {
        if(Previous>=At||TestTime<At) continue;
        FString Base=FPaths::ProjectSavedDir()/FString::Printf(TEXT("Studio-%d"),At);
        if(At==6)
        {
            TArray<FColor> Pixels;
            FIntVector Extent;
            if(FSlateApplication::Get().TakeScreenshot(Panel.ToSharedRef(),Pixels,Extent)&&Pixels.Num()==Extent.X*Extent.Y)
            {
                for(auto& C:Pixels) C.A=255;
                TArray64<uint8> Png;
                FImageUtils::PNGCompressImageArray(Extent.X,Extent.Y,Pixels,Png);
                FFileHelper::SaveArrayToFile(Png,*(Base+TEXT("-UI.png")));
            }
        }
        FString Extra;
        if(Avatar)
        {
            for(auto& Item:Mapping)
                for(auto& Bind:Item.Value)
                    Extra+=FString::Printf(TEXT("\n%s => %s %.2f actual %.2f found %d"),*Item.Key.ToString(),*Bind.Key.ToString(),
                        Bind.Value,Mesh->GetMorphTarget(Bind.Key),Avatar->SkeletalMesh->FindMorphTarget(Bind.Key)!=nullptr);
            Extra+=FString::Printf(TEXT("\nMorphs: %d Active: %d"),Avatar->SkeletalMesh->GetMorphTargets().Num(),Mesh->ActiveMorphTargets.Num());
        }
        TArray<FColor> Colors;
        if(Screen->GameThread_GetRenderTargetResource()->ReadPixels(Colors))
        {
            for(auto& C:Colors) C.A=255;
            TArray64<uint8> Encoded;
            FImageUtils::PNGCompressImageArray(Screen->SizeX,Screen->SizeY,Colors,Encoded);
            FFileHelper::SaveArrayToFile(Encoded,*(Base+TEXT(".png")));
        }
        FFileHelper::SaveStringToFile(FString::Printf(TEXT("model=%d bindings=%d headZ=%.1f status=%s yaw=%.2f jaw=%.2f fps=%.1f output=%d %s"),
            Avatar!=nullptr,Mapping.Num(),HeadZ,*Tracker.Status,Tracker.Pose.Head.Yaw,
            Tracker.Pose.Shapes.FindRef("aa"),FPS,Output.IsValid(),*Message)+Extra,*(Base+TEXT(".txt")));
    }
    if(TestTime>10) FPlatformMisc::RequestExit(false);
}

void AStudioMode::EndPlay(const EEndPlayReason::Type Reason)
{
    Tracker.Stop();
    if(!Testing) Opt.Settings(true);
    if(auto Window=Output.Pin()) Window->RequestDestroyWindow();
    if(Panel&&GetWorld()->GetGameViewport()) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(Panel.ToSharedRef());
    Panel.Reset();
    Super::EndPlay(Reason);
}
