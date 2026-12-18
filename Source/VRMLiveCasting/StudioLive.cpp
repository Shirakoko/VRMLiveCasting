#include "StudioLive.h"
#include "StudioLiveInternal.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "RenderingThread.h"
#include "RHIGPUReadback.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
extern "C" {
#include <libavutil/log.h>
}

using namespace StudioLiveInternal;
namespace
{
struct FRenderCapture
{
    struct FSlot
    {
        TUniquePtr<FRHIGPUTextureReadback> Copy;
        double At=0;
    };
    FSlot Slots[3]; // Accessed only from the render thread.
    TSharedPtr<FVideoFrame,ESPMode::ThreadSafe> Pool[12];
    double LastPublished=0;
    const TSharedRef<FMediaBus,ESPMode::ThreadSafe> Bus;
    explicit FRenderCapture(TSharedRef<FMediaBus,ESPMode::ThreadSafe> In):Bus(In){}
    void Render(FRHICommandListImmediate& Commands,FTextureRenderTargetResource* Target,double At,bool bEnqueue)
    {
        if(!Bus->bStreaming.load()) return;
        // Drain completed copies in timestamp order. Publishing only the newest
        // would throw out usable frames whenever the render thread catches up.
        TArray<FSlot*,TInlineAllocator<3>> ReadySlots;
        for(auto& Slot:Slots)
            if(Slot.At&&Slot.Copy->IsReady()) ReadySlots.Add(&Slot);
        ReadySlots.Sort([](const FSlot& A,const FSlot& B){return A.At<B.At;});
        for(auto* Ready:ReadySlots)
        {
            if(Ready->At<=LastPublished){ Ready->At=0; continue; }
            int32 Pitch=0,Height=0;
            auto* Data=static_cast<const uint8*>(Ready->Copy->Lock(Pitch,&Height));
            if(Data&&Pitch>=VideoWidth&&Height>=VideoHeight)
            {
                for(auto& Frame:Pool)
                {
                    if(Frame&&Frame.GetSharedReferenceCount()!=1) continue;
                    if(!Frame)
                    {
                        Frame=MakeShared<FVideoFrame,ESPMode::ThreadSafe>();
                        Frame->Pixels.SetNumUninitialized(VideoWidth*VideoHeight*4);
                    }
                    Frame->At=Ready->At;
                    for(int32 Y=0;Y<VideoHeight;++Y)
                        FMemory::Memcpy(Frame->Pixels.GetData()+Y*VideoWidth*4,Data+Y*Pitch*4,VideoWidth*4);
                    LastPublished=Frame->At;
                    FScopeLock Lock(&Bus->Lock);
                    if(Bus->Video.Num()>=9) Bus->Video.RemoveAt(0,1,EAllowShrinking::No);
                    Bus->Video.Add(Frame);
                    break;
                }
            }
            if(Data) Ready->Copy->Unlock();
            Ready->At=0;
        }
        if(!bEnqueue) return;
        FSlot* Empty=nullptr;
        for(auto& Slot:Slots) if(!Slot.At){Empty=&Slot;break;}
        if(!Empty) return; // The sender records the missing frame when it repeats the previous image.
        auto* Texture=Target->GetRenderTargetTexture().GetReference();
        if(!Texture) return;
        if(!Empty->Copy) Empty->Copy=MakeUnique<FRHIGPUTextureReadback>(TEXT("StudioLiveFrame"));
        Empty->Copy->EnqueueCopy(Commands,Texture);
        Empty->At=At;
    }
};
FString PrefsPath(){ return FPaths::ProjectSavedDir()/TEXT("Live/Settings.json"); }
}

struct FStudioLive::FImpl
{
    TSharedRef<FMediaBus,ESPMode::ThreadSafe> Bus=MakeShared<FMediaBus,ESPMode::ThreadSafe>();
    TSharedRef<FRenderCapture,ESPMode::ThreadSafe> Capture=MakeShared<FRenderCapture,ESPMode::ThreadSafe>(Bus);
    FAudioMixer Mixer{Bus};
    FStream Stream{Bus};
    TArray<FStudioAudioSource> Sources;
    FStudioStreamSettings Settings;
    FString EncryptedKey;
    double NextFrame=0,SaveAt=0;
    bool bTest=false;

    void Load()
    {
        FString Contents;
        TSharedPtr<FJsonObject> Root;
        if(!FFileHelper::LoadFileToString(Contents,*PrefsPath())||
           !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Contents),Root)||!Root) return;
        int32 Version=0;
        if(!Root->TryGetNumberField(TEXT("version"),Version)||Version!=1) return;
        Root->TryGetStringField(TEXT("server"),Settings.Server);
        Root->TryGetNumberField(TEXT("height"),Settings.Height);
        Root->TryGetNumberField(TEXT("fps"),Settings.Fps);
        Root->TryGetNumberField(TEXT("kbps"),Settings.Kbps);
        Settings.Height=Settings.Height==720?720:1080;
        Settings.Fps=Settings.Fps==60?60:30;
        Settings.Kbps=FMath::Clamp(Settings.Kbps,500,30000);
        Root->TryGetStringField(TEXT("keyDpapi"),EncryptedKey);
        Settings.Key=UnprotectKey(EncryptedKey);
        Settings.bRemember=!Settings.Key.IsEmpty();
        const TArray<TSharedPtr<FJsonValue>>* List=nullptr;
        if(!Root->TryGetArrayField(TEXT("sources"),List)) return;
        for(const auto& Value:*List)
        {
            if(Sources.Num()>=MaxSources) break;
            const TSharedPtr<FJsonObject>* Item=nullptr;
            if(!Value||!Value->TryGetObject(Item)||!*Item) continue;
            const auto& Object=**Item;
            FString Id;
            int32 Kind;
            FStudioAudioSource S;
            if(!Object.TryGetStringField(TEXT("id"),Id)||!FGuid::Parse(Id,S.Id)||!S.Id.IsValid()||
               Sources.ContainsByPredicate([&](const auto& Other){return Other.Id==S.Id;})||
               !Object.TryGetNumberField(TEXT("kind"),Kind)||Kind<0||Kind>2||
               !Object.TryGetStringField(TEXT("selector"),S.Target.Selector)||S.Target.Selector.IsEmpty()) continue;
            S.Kind=EStudioAudioKind(Kind);
            Object.TryGetStringField(TEXT("name"),S.Name);
            Object.TryGetStringField(TEXT("label"),S.Target.Label);
            double Db=0;
            Object.TryGetNumberField(TEXT("db"),Db);
            S.GainDb=FMath::IsFinite(Db)?float(FMath::Clamp(Db,-60.,12.)):0;
            Object.TryGetBoolField(TEXT("muted"),S.bMuted);
            Object.TryGetBoolField(TEXT("off"),S.bOff);
            Sources.Add(MoveTemp(S));
        }
    }
    bool Save()
    {
        if(bTest) return true;
        auto Root=MakeShared<FJsonObject>();
        Root->SetNumberField(TEXT("version"),1);
        Root->SetStringField(TEXT("server"),Settings.Server);
        Root->SetNumberField(TEXT("height"),Settings.Height);
        Root->SetNumberField(TEXT("fps"),Settings.Fps);
        Root->SetNumberField(TEXT("kbps"),Settings.Kbps);
        if(Settings.bRemember&&!EncryptedKey.IsEmpty()) Root->SetStringField(TEXT("keyDpapi"),EncryptedKey);
        TArray<TSharedPtr<FJsonValue>> List;
        for(const auto& S:Sources)
        {
            auto Object=MakeShared<FJsonObject>();
            Object->SetStringField(TEXT("id"),S.Id.ToString());
            Object->SetNumberField(TEXT("kind"),uint8(S.Kind));
            Object->SetStringField(TEXT("name"),S.Name);
            Object->SetStringField(TEXT("label"),S.Target.Label);
            Object->SetStringField(TEXT("selector"),S.Target.Selector);
            Object->SetNumberField(TEXT("db"),S.GainDb);
            Object->SetBoolField(TEXT("muted"),S.bMuted);
            Object->SetBoolField(TEXT("off"),S.bOff);
            List.Add(MakeShared<FJsonValueObject>(Object));
        }
        Root->SetArrayField(TEXT("sources"),List);
        FString Text;
        const FString Path=PrefsPath(), Part=Path+TEXT(".tmp");
        return FJsonSerializer::Serialize(Root,TJsonWriterFactory<>::Create(&Text))&&
            IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path),true)&&
            FFileHelper::SaveStringToFile(Text,*Part,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)&&
            IFileManager::Get().Move(*Path,*Part,true);
    }
};

FStudioLive::FStudioLive(bool bTest)
{
    // FFmpeg protocol errors can contain the complete authenticated URL. Surface only
    // our own structured error messages, including from background encoder threads.
    static const bool bQuiet=[](){ av_log_set_level(AV_LOG_QUIET); return true; }();
    (void)bQuiet;
    Impl=MakeUnique<FImpl>();
    Impl->bTest=bTest;
    if(!bTest) Impl->Load();
}
FStudioLive::~FStudioLive()
{
    if(Impl->SaveAt>0) Impl->Save();
}
void FStudioLive::Tick(UTextureRenderTarget2D* Target)
{
    const double Now=FPlatformTime::Seconds();
    if(Impl->SaveAt>0&&Now>=Impl->SaveAt){ Impl->Save(); Impl->SaveAt=0; }
    if(!Target||!Impl->Bus->bStreaming.load())
    {
        if(Impl->NextFrame>0) Impl->Capture=MakeShared<FRenderCapture,ESPMode::ThreadSafe>(Impl->Bus);
        Impl->NextFrame=0;
        return;
    }
    auto* Resource=Target->GameThread_GetRenderTargetResource();
    const double Interval=1./Impl->Settings.Fps;
    const bool bEnqueue=Impl->Settings.Fps==60||Now+.004>=Impl->NextFrame;
    if(bEnqueue) Impl->NextFrame=FMath::Max(Now-.004,Impl->NextFrame)+Interval;
    ENQUEUE_RENDER_COMMAND(StudioLiveReadback)(
        [Capture=Impl->Capture,Resource,Now,bEnqueue](FRHICommandListImmediate& Commands)
        { Capture->Render(Commands,Resource,Now,bEnqueue); });
}
const TArray<FStudioAudioSource>& FStudioLive::Sources() const {return Impl->Sources;}
const FStudioAudioSource* FStudioLive::Find(FGuid Id) const
{
    return Impl->Sources.FindByPredicate([&](const auto& S){return S.Id==Id;});
}
FStudioAudioMeter FStudioLive::Meter(FGuid Id) const {return Impl->Mixer.Meter(Id);}
bool FStudioLive::Conflicts(EStudioAudioKind Kind,FGuid Except) const
{
    return Kind!=EStudioAudioKind::Input&&Impl->Sources.ContainsByPredicate([&](const auto& S){
        return S.Id!=Except&&S.bEnabled&&S.Kind!=EStudioAudioKind::Input&&S.Kind!=Kind;
    });
}
bool FStudioLive::SetSource(FStudioAudioSource Source,bool bReplaceConflicts,FString& Reason)
{
    auto* Existing=Impl->Sources.FindByPredicate([&](const auto& S){return S.Id==Source.Id;});
    if(!Existing&&Impl->Sources.Num()>=MaxSources){ Reason=TEXT("最多可添加 12 个音频来源。"); return false; }
    Source.Name=Source.Name.TrimStartAndEnd().Left(80);
    if(Source.Name.IsEmpty()||Source.Target.Selector.IsEmpty())
    { Reason=TEXT("请填写来源名称并选择设备或应用。"); return false; }
    if(Source.bEnabled&&Source.Kind==EStudioAudioKind::Application&&(!SupportsApplications()||!Source.Target.Pid))
    { Reason=TEXT("请重新选择正在运行的应用。"); return false; }
    for(const auto& S:Impl->Sources)
    {
        if(S.Id==Source.Id||!Source.bEnabled||!S.bEnabled||S.Kind!=Source.Kind) continue;
        const bool Duplicate=S.Kind==EStudioAudioKind::Application?
            SameApplicationTree(S.Target.Pid,Source.Target.Pid):S.Target.Selector==Source.Target.Selector;
        if(Duplicate){ Reason=TEXT("这个设备或应用已经在采集。"); return false; }
    }
    if(Source.bEnabled&&Conflicts(Source.Kind,Source.Id))
    {
        if(!bReplaceConflicts){ Reason=TEXT("桌面音频和应用音频不能同时开启。"); return false; }
        for(auto& S:Impl->Sources)
            if(S.Id!=Source.Id&&S.Kind!=EStudioAudioKind::Input&&S.Kind!=Source.Kind&&S.bEnabled)
            { S.bEnabled=false; Impl->Mixer.Remove(S.Id); }
    }
    const FString Status=Existing?Impl->Mixer.Meter(Source.Id).Status:FString();
    const bool Restart=!Existing||Existing->Target.Selector!=Source.Target.Selector||Existing->Target.Pid!=Source.Target.Pid||
        Existing->Kind!=Source.Kind||(Source.bEnabled&&Status!=TEXT("正在采集")&&Status!=TEXT("正在打开…"));
    if(!Source.Id.IsValid()) Source.Id=FGuid::NewGuid();
    Impl->Mixer.Apply(Source,Restart);
    if(Existing) *Existing=MoveTemp(Source); else Impl->Sources.Add(MoveTemp(Source));
    Impl->SaveAt=FPlatformTime::Seconds()+.3;
    return true;
}
void FStudioLive::Remove(FGuid Id)
{
    Impl->Mixer.Remove(Id);
    Impl->Sources.RemoveAll([&](const auto& S){return S.Id==Id;});
    Impl->SaveAt=FPlatformTime::Seconds()+.3;
}
void FStudioLive::SetMix(FGuid Id,float Db,bool Muted,bool Off)
{
    if(!FMath::IsFinite(Db)) return;
    if(auto* S=Impl->Sources.FindByPredicate([&](const auto& Value){return Value.Id==Id;}))
    {
        S->GainDb=FMath::Clamp(Db,-60.f,12.f);
        S->bMuted=Muted;
        S->bOff=Off;
        Impl->Mixer.Apply(*S,false);
        Impl->SaveAt=FPlatformTime::Seconds()+.5;
    }
}
const FStudioStreamSettings& FStudioLive::Settings() const {return Impl->Settings;}
bool FStudioLive::SetSettings(FStudioStreamSettings Settings,FString& Reason)
{
    if(IsActive()){ Reason=TEXT("请先停止推流。"); return false; }
    Settings.Server=Settings.Server.TrimStartAndEnd();
    Settings.Key=Settings.Key.TrimStartAndEnd();
    if(!Settings.Server.IsEmpty()||!Settings.Key.IsEmpty())
    {
        auto Candidate=Settings;
        if(Candidate.Key.IsEmpty()) Candidate.Key=TEXT("unconfigured");
        if(!Candidate.Validate(Reason)) return false;
    }
    FString Encrypted;
    if(Settings.bRemember&&!ProtectKey(Settings.Key,Encrypted))
    { Reason=TEXT("Windows 无法加密推流码。"); return false; }
    Swap(Impl->Settings,Settings);
    Swap(Impl->EncryptedKey,Encrypted);
    if(!Impl->Save())
    {
        Swap(Impl->Settings,Settings);
        Swap(Impl->EncryptedKey,Encrypted);
        Reason=TEXT("无法写入直播设置。");
        return false;
    }
    Impl->SaveAt=0;
    return true;
}
bool FStudioLive::Start(FString& Reason){ return Impl->Stream.Start(Impl->Settings,Reason); }
void FStudioLive::Stop(){ Impl->Stream.Stop(); }
FStudioLiveStatus FStudioLive::Status() const { return Impl->Stream.Status(); }
bool FStudioLive::IsActive() const
{
    const auto State=Status().State;
    return State!=EStudioLiveState::Idle&&State!=EStudioLiveState::Failed;
}
