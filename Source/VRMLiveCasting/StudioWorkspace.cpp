#include "StudioMode.h"
#include "StudioWindowCapture.h"
#include "Async/Async.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "TimerManager.h"
#include "TextureResource.h"
#include <webp/decode.h>

namespace
{
struct FPictureData
{
    TArray64<uint8> Pixels;
    int32 Width=0,Height=0;
    FString Error;
};

bool AllowedExtent(int64 Width,int64 Height)
{
    return Width>0&&Height>0&&Width<=8192&&Height<=8192&&Width*Height<=33554432;
}

FPictureData ReadPicture(const FString& Path,IImageWrapperModule& Images)
{
    FPictureData Result;
    auto File=TUniquePtr<FArchive>(IFileManager::Get().CreateFileReader(*Path));
    if(!File){ Result.Error=TEXT("找不到图片或无法读取"); return Result; }
    if(File->TotalSize()<=0||File->TotalSize()>64*1024*1024)
    { Result.Error=TEXT("图片为空或超过 64 MB"); return Result; }
    TArray<uint8> Bytes;
    Bytes.SetNumUninitialized(File->TotalSize());
    File->Serialize(Bytes.GetData(),Bytes.Num());
    if(File->IsError()){ Result.Error=TEXT("无法读取图片"); return Result; }
    File.Reset();
    Result.Error=TEXT("图片损坏或格式不受支持");
    auto TooLarge=[&]{Result.Error=TEXT("图片最多 8192 像素 / 边，且不超过 3200 万像素");};

    const EImageFormat Type=Images.DetectImageFormat(Bytes.GetData(),Bytes.Num());
    if(Type==EImageFormat::PNG||Type==EImageFormat::JPEG)
    {
        auto Wrapper=Images.CreateImageWrapper(Type);
        if(!Wrapper||!Wrapper->SetCompressed(Bytes.GetData(),Bytes.Num())) return Result;
        if(!AllowedExtent(Wrapper->GetWidth(),Wrapper->GetHeight())){ TooLarge(); return Result; }
        Result.Width=Wrapper->GetWidth();
        Result.Height=Wrapper->GetHeight();
        if(!Wrapper->GetRaw(ERGBFormat::BGRA,8,Result.Pixels)||Result.Pixels.Num()!=int64(Result.Width)*Result.Height*4)
            return Result;
    }
    else
    {
        WebPBitstreamFeatures Features;
        if(WebPGetFeatures(Bytes.GetData(),Bytes.Num(),&Features)!=VP8_STATUS_OK) return Result;
        if(Features.has_animation){ Result.Error=TEXT("仅支持静态 WebP"); return Result; }
        if(!AllowedExtent(Features.width,Features.height)){ TooLarge(); return Result; }
        Result.Width=Features.width;
        Result.Height=Features.height;
        Result.Pixels.SetNumUninitialized(int64(Result.Width)*Result.Height*4);
        if(!WebPDecodeBGRAInto(Bytes.GetData(),Bytes.Num(),Result.Pixels.GetData(),Result.Pixels.Num(),Result.Width*4))
            return Result;
    }
    Result.Error.Reset();
    return Result;
}
}

void AStudioMode::DecodePicture(const FString& Path)
{
    const FString Key=Path.ToLower();
    if(Pictures.Contains(Key)||PendingPictures.Contains(Key)||PictureErrors.Contains(Key)) return;
    PendingPictures.Add(Key);
    auto& Images=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    TWeakObjectPtr<AStudioMode> Weak(this);
    Async(EAsyncExecution::ThreadPool,[Weak,Path,Key,ImagesPtr=&Images]() {
        auto Data=ReadPicture(Path,*ImagesPtr);
        AsyncTask(ENamedThreads::GameThread,[Weak,Key,Data=MoveTemp(Data)]() mutable {
            auto* Studio=Weak.Get();
            if(!Studio||Studio->bClosing) return;
            Studio->PendingPictures.Remove(Key);
            if(!Studio->Look.Layers.ContainsByPredicate([&Key](const FStudioLayer& L){
                return L.Type==EStudioLayerType::Picture&&L.Path.Equals(Key,ESearchCase::IgnoreCase); })) return;
            UTexture2D* Texture=nullptr;
            if(Data.Error.IsEmpty())
            {
                Texture=UTexture2D::CreateTransient(Data.Width,Data.Height,PF_B8G8R8A8,NAME_None,Data.Pixels);
                if(Texture)
                {
                    Texture->SRGB=true;
                    Texture->AddressX=Texture->AddressY=TA_Clamp;
                    Texture->UpdateResource();
                }
                else Data.Error=TEXT("无法创建图片纹理");
            }
            if(Texture) Studio->Pictures.Add(Key,Texture);
            else Studio->PictureErrors.Add(Key,MoveTemp(Data.Error));
            Studio->bCompositeDirty=true;
        });
    });
}

FStudioLayer* AStudioMode::FindLayer(FGuid Id)
{
    return Look.Layers.FindByPredicate([Id](const FStudioLayer& L){return L.Id==Id;});
}

FString AStudioMode::LayerStatus(const FStudioLayer& L) const
{
    if(!L.bVisible) return TEXT("已隐藏");
    if(L.IsLiveCapture())
    {
        if(const auto* Status=WindowStatus.Find(L.Id)) return *Status;
        return L.Type==EStudioLayerType::Display?TEXT("未连接 · 请选择屏幕"):TEXT("未连接 · 请选择窗口");
    }
    if(const auto* Error=PictureErrors.Find(L.Path.ToLower())) return *Error;
    return Pictures.Contains(L.Path.ToLower())?FString():FString(TEXT("加载图片中…"));
}

void AStudioMode::SelectLayer(FGuid Id)
{
    SelectedLayer=Id;
    bAdjustBackground=Id.IsValid();
    BackgroundMessage.Reset();
}

void AStudioMode::ApplyBackdrop()
{
    if(!BackdropTarget||!Backdrop) return;
    TArray<UTexture2D*,TInlineAllocator<FStudioLibrary::MaxLayers>> Sources;
    TSet<FString> Wanted;
    TMap<FGuid,FIntPoint> NextSizes;
    if(WindowCapture) WindowCapture->BeginFrame();
    for(const auto& L:Look.Layers)
    {
        UTexture2D* Texture=nullptr;
        if(L.Type==EStudioLayerType::Picture)
        {
            const FString Key=L.Path.ToLower();
            Wanted.Add(Key);
            if(L.bVisible)
            {
                if(auto* Picture=Pictures.Find(Key)) Texture=Picture->Get();
                else DecodePicture(L.Path);
            }
        }
        else if(L.bVisible&&WindowCapture)
            Texture=WindowCapture->Frame(L.WindowSelection,L.Type==EStudioLayerType::Display,L.bCursor,
                WindowStatus.FindOrAdd(L.Id),bCompositeDirty);
        Sources.Add(Texture);
        if(Texture) NextSizes.Add(L.Id,FIntPoint(Texture->GetSizeX(),Texture->GetSizeY()));
    }
    if(WindowCapture) WindowCapture->EndFrame([this](FGuid Key){
        auto Uses=[Key](const FStudioLook& Layout){
            return Layout.Layers.ContainsByPredicate([Key](const auto& L){return L.WindowSelection==Key;});
        };
        return Uses(Look)||Library.Scenes.ContainsByPredicate([&Uses](const auto& Scene){return Uses(Scene.Look);});
    });
    for(auto It=Pictures.CreateIterator();It;++It) if(!Wanted.Contains(It.Key())) It.RemoveCurrent();
    for(auto It=PictureErrors.CreateIterator();It;++It) if(!Wanted.Contains(It.Key())) It.RemoveCurrent();
    for(auto It=WindowStatus.CreateIterator();It;++It) if(!FindLayer(It.Key())) It.RemoveCurrent();
    bCompositeDirty|=!SourceSizes.OrderIndependentCompareEqual(NextSizes)||Look.Color!=CompositedColor||Look.Layers!=CompositedLayers;
    SourceSizes=MoveTemp(NextSizes);
    if(!bCompositeDirty) return;
    bCompositeDirty=false;
    CompositedColor=Look.Color;
    CompositedLayers=Look.Layers;
    FCanvas Canvas(BackdropTarget->GameThread_GetRenderTargetResource(),nullptr,GetWorld(),GetWorld()->GetFeatureLevel());
    Canvas.Clear(Look.Color);
    const FVector2D Extent(BackdropTarget->SizeX,BackdropTarget->SizeY);
    for(int32 I=0;I<Sources.Num();++I)
    {
        const auto& L=Look.Layers[I];
        auto* Texture=Sources[I];
        FStudioLayerQuad Quad;
        if(!Texture||!L.bVisible||L.Opacity<=0||!StudioLayerQuad(L,SourceSizes.FindChecked(L.Id),Quad)) continue;
        Canvas.PushDepthSortKey(-I);
        FCanvasTileItem Tile(Quad.Min*Extent,Texture->GetResource(),(Quad.Max-Quad.Min)*Extent,
            Quad.UVMin,Quad.UVMax,FLinearColor(1,1,1,L.Opacity));
        Tile.BlendMode=SE_BLEND_Translucent;
        Canvas.DrawItem(Tile);
        Canvas.PopDepthSortKey();
    }
    Canvas.Flush_GameThread();
}

void AStudioMode::RequestPicture(const FString& Path,FGuid Replace)
{
    if(Busy()) return;
    auto* L=FindLayer(Replace);
    if(!L)
    {
        if(Look.Layers.Num()>=FStudioLibrary::MaxLayers){ BackgroundMessage=TEXT("最多添加 8 个图层"); return; }
        L=&Look.Layers.AddDefaulted_GetRef();
        L->Id=FGuid::NewGuid();
        L->Fit=EStudioFit::Fill;
    }
    if(L->bLocked||L->Type!=EStudioLayerType::Picture) return;
    L->Path=Path;
    L->Name=FPaths::GetCleanFilename(Path);
    PictureErrors.Remove(Path.ToLower());
    SelectLayer(L->Id);
    ScheduleSave();
    DecodePicture(Path);
}

void AStudioMode::EditLayer(FGuid Id,TFunctionRef<void(FStudioLayer&)> Edit)
{
    if(Busy()) return;
    if(auto* L=FindLayer(Id))
    {
        const auto Before=*L;
        Edit(*L);
        L->Normalize();
        if(Before!=*L) ScheduleSave();
    }
}

void AStudioMode::MoveLayer(FGuid Id,int32 Index)
{
    if(Busy()||!Look.Layers.IsValidIndex(Index)) return;
    for(int32 I=0;I<Look.Layers.Num();++I)
        if(Look.Layers[I].Id==Id&&!Look.Layers[I].bLocked&&I!=Index)
        {
            auto Layer=Look.Layers[I];
            Look.Layers.RemoveAt(I);
            Look.Layers.Insert(MoveTemp(Layer),Index);
            ScheduleSave();
            break;
        }
}

void AStudioMode::ApplyColor(FLinearColor Color)
{
    if(Busy()) return;
    Look.Color=Color;
    ScheduleSave();
}

void AStudioMode::RestoreWorkspace(const FString& ModelOverride)
{
    WorkingPath=FStudioLibrary::DefaultPath();
    if(FPaths::FileExists(WorkingPath)&&!Library.Read(WorkingPath))
    {
        bLibraryWritable=false;
        SceneMessage=TEXT("无法读取场景库，原文件未更改");
    }
    else if(FPaths::FileExists(WorkingPath)) Look=Library.Working;
    if(!bLibraryWritable||!FPaths::FileExists(WorkingPath))
    {
        Look.Model=Opt.File;
        Look.Color=Opt.Color;
        Look.Frame.Zoom=Opt.Zoom;
        Look.Frame.Height=Opt.Height;
        Look.Light=Opt.Light;
        Look.Normalize();
    }
    const FString Model=ModelOverride.IsEmpty()?Look.Model:ModelOverride;
    if(!Model.IsEmpty())
    {
        Look.Model.Reset();
        RequestAvatar(Model);
    }
    if(Library.bNeedsV1Backup) ScheduleSave();
    ApplyBackdrop();
}

bool AStudioMode::IsDirty() const
{
    const auto* Scene=Library.Find(Library.Selected);
    return Scene?!(Scene->Look==Look):!(Look==FStudioLook());
}

void AStudioMode::ScheduleSave()
{
    if(!Testing&&!bClosing) WorkingSaveAt=FPlatformTime::Seconds()+.6;
}

void AStudioMode::SaveWorkspace()
{
    WorkingSaveAt=0;
    Opt.Settings(true);
    if(!bLibraryWritable) return;
    FStudioLibrary Next=Library;
    Next.Working=Look;
    SaveLibrary(MoveTemp(Next));
}

bool AStudioMode::SaveLibrary(FStudioLibrary Next)
{
    if(!bLibraryWritable||!Next.Write(WorkingPath))
    {
        SceneMessage=TEXT("无法写入场景库，预设未修改");
        return false;
    }
    Next.bNeedsV1Backup=false;
    Library=MoveTemp(Next);
    return true;
}

bool AStudioMode::SaveScene(FGuid Id,const FString& NewName)
{
    if(Busy()) return false;
    FStudioLibrary Next=Library;
    FStudioScene* Scene=nullptr;
    if(!Id.IsValid())
    {
        const FString Name=NewName.TrimStartAndEnd();
        SceneMessage=Next.ValidateName(Name);
        if(!SceneMessage.IsEmpty()) return false;
        if(Next.Scenes.Num()>=128){ SceneMessage=TEXT("最多保存 128 个场景"); return false; }
        Id=FGuid::NewGuid();
        Scene=&Next.Scenes.AddDefaulted_GetRef();
        Scene->Id=Id;
        Scene->Name=Name;
    }
    else Scene=Next.Scenes.FindByPredicate([Id](const FStudioScene& Entry){return Entry.Id==Id;});
    if(!Scene) return false;
    Scene->Look=Look;
    Next.Selected=Id;
    Next.Working=Look;
    if(!SaveLibrary(MoveTemp(Next))) return false;
    SceneMessage=TEXT("已保存场景");
    return true;
}

bool AStudioMode::RemoveScene(FGuid Id)
{
    FStudioLibrary Next=Library;
    if(Busy()||!Next.Scenes.RemoveAll([Id](const FStudioScene& Item){return Item.Id==Id;})) return false;
    if(Next.Selected==Id) Next.Selected.Invalidate();
    Next.Working=Look;
    if(!SaveLibrary(MoveTemp(Next))) return false;
    SceneMessage=TEXT("已删除预设，保留当前画面");
    return true;
}

bool AStudioMode::RenameScene(FGuid Id,const FString& NewName)
{
    if(Busy()) return false;
    FStudioLibrary Next=Library;
    auto* Scene=Next.Scenes.FindByPredicate([Id](const FStudioScene& Item){return Item.Id==Id;});
    if(!Scene) return false;
    const FString Name=NewName.TrimStartAndEnd();
    SceneMessage=Next.ValidateName(Name,Id);
    if(!SceneMessage.IsEmpty()) return false;
    Scene->Name=Name;
    Next.Working=Look;
    if(!SaveLibrary(MoveTemp(Next))) return false;
    SceneMessage=TEXT("已重命名");
    return true;
}

void AStudioMode::SwitchScene(FGuid Id)
{
    if(Busy()) return;
    FStudioLook Next;
    if(Id.IsValid())
    {
        const auto* Scene=Library.Find(Id);
        if(!Scene) return;
        Next=Scene->Look;
    }
    else
    {
        Next.Model=Look.Model;
        Next.Frame=Look.Frame;
        Next.Light=Look.Light;
        Next.LightColor=Look.LightColor;
    }
    bSceneLoading=true;
    SceneMessage=TEXT("正在切换场景…");
    FTimerHandle Deferred;
    GetWorldTimerManager().SetTimer(Deferred,FTimerDelegate::CreateWeakLambda(this,[this,Id,Next=MoveTemp(Next)]{
        CompleteScene(Id,Next);
    }),.06f,false);
}

void AStudioMode::CompleteScene(FGuid Id,FStudioLook Next)
{
    bSceneLoading=false;
    if(Next.Model.IsEmpty()) ClearAvatar();
    else if((!Avatar||!FPaths::IsSamePath(Next.Model,Look.Model))&&!LoadAvatar(Next.Model))
    {
        SceneMessage=TEXT("未切换场景：")+Message;
        Message.Reset();
        return;
    }
    Look=MoveTemp(Next);
    Library.Selected=Id;
    SelectLayer({});
    bAdjustBackground=ActiveTab==3&&bInspector;
    WindowStatus.Reset();
    Message.Reset();
    BackgroundMessage.Reset();
    SceneMessage=Id.IsValid()?TEXT("已切换场景"):TEXT("新场景 · 尚未保存");
    ScheduleSave();
}

void AStudioMode::RemoveLayer(FGuid Id)
{
    if(Busy()||!Look.Layers.RemoveAll([Id](const auto& L){return L.Id==Id&&!L.bLocked;})) return;
    if(SelectedLayer==Id)
    {
        SelectLayer({});
        bAdjustBackground=bInspector&&ActiveTab==3;
    }
    ScheduleSave();
}

void AStudioMode::ResetPreview()
{
    if(bAdjustBackground)
    {
        EditLayer(SelectedLayer,[](FStudioLayer& L){
            if(L.bLocked) return;
            L.Center=FVector2D(.5);
            L.Size=FVector2D(L.Type==EStudioLayerType::Window?.8:1.);
            L.Crop=FVector4(0,0,0,0);
        });
    }
    else ApplyPreset(2);
}

void AStudioMode::ApplyPreset(int32 Index)
{
    if(!CanEditCamera()||Index<0||Index>3) return;
    auto& Frame=Look.Frame;
    Frame=FStudioFraming();
    if(Index!=2&&AvatarBounds.IsValid)
    {
        const double Top=AvatarBounds.Max.Z;
        const double Foot=AvatarBounds.Min.Z;
        const double Span=FMath::Max(Top-Foot,1.);
        const double Chest=FMath::Clamp(Shoulder.Z,Foot,Top);
        const double Bottom=Index==0?FMath::Min(Chest,HeadZ-Span*.035):Index==1?Chest-Span*.13:Foot;
        const double Tan=FMath::Tan(FMath::DegreesToRadians(19.));
        const double ViewHeight=FMath::Max((Top-Bottom)*1.16,Span*.13);
        Frame.Zoom=Size*1.55/(ViewHeight*(16./9.)/(2*Tan)+FMath::Max(0.,AvatarBounds.Max.X));
        Frame.Normalize();
        Frame.Height=((Top+Bottom)*.5-HeadZ)/Size-.215+.30/Frame.Zoom;
        Frame.Pan=AvatarBounds.GetCenter().Y/Size;
        Frame.Normalize();
    }
    ScheduleSave();
}

void AStudioMode::ApplyLayout(int32 Index)
{
    if(Busy()) return;
    int32 Source=INDEX_NONE;
    for(int32 I=Look.Layers.Num()-1;I>=0;--I)
    {
        const auto& L=Look.Layers[I];
        if((Index==0?L.Type==EStudioLayerType::Picture:L.IsLiveCapture())&&L.bVisible&&!L.bLocked) { Source=I; break; }
    }
    if(Source==INDEX_NONE)
    {
        BackgroundMessage=Index==0?TEXT("请先添加并显示未锁定的图片"):TEXT("请先添加并显示未锁定的窗口或屏幕");
        return;
    }
    auto& L=Look.Layers[Source];
    SelectLayer(L.Id);
    L.Center=Index==2?FVector2D(.33,.45):FVector2D(.5);
    L.Size=Index==2?FVector2D(.62,.82):FVector2D(1);
    L.Fit=Index==2?EStudioFit::Fit:EStudioFit::Fill;
    L.bOverflowFill=false;
    if(Source!=Look.Layers.Num()-1)
    {
        auto Top=L;
        Look.Layers.RemoveAt(Source);
        Look.Layers.Add(MoveTemp(Top));
    }
    ScheduleSave();
}

void AStudioMode::Calibrate()
{
    CalibrationMessage=Tracker.Calibrate()?TEXT("已校准"):TEXT("请正对镜头，等面部追踪就绪后再校准");
    CalibrationUntil=FPlatformTime::Seconds()+4;
}
