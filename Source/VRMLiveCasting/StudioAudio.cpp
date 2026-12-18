#include "StudioLiveInternal.h"
#include "StudioWindowCapture.h"
#include "Async/Async.h"
#include "Misc/Base64.h"
#include "Misc/ScopeLock.h"
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/AllowWindowsPlatformAtomics.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#pragma push_macro("NTDDI_VERSION")
#undef NTDDI_VERSION
#define NTDDI_VERSION NTDDI_WIN10_FE
#include <audioclientactivationparams.h>
#pragma pop_macro("NTDDI_VERSION")
#include <propidl.h>
#include <tlhelp32.h>
#include <wincrypt.h>
#include <winternl.h>
#include <wrl.h>
#include "Windows/HideWindowsPlatformAtomics.h"
#include "Windows/HideWindowsPlatformTypes.h"
extern "C" {
#include <libswresample/swresample.h>
}

using Microsoft::WRL::ComPtr;
namespace StudioLiveInternal
{
namespace
{
struct FComApartment
{
    HRESULT Result=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    ~FComApartment(){ if(SUCCEEDED(Result)) CoUninitialize(); }
};
struct FWinHandle
{
    HANDLE Value=nullptr;
    explicit FWinHandle(HANDLE In):Value(In){}
    ~FWinHandle(){ if(Value&&Value!=INVALID_HANDLE_VALUE) CloseHandle(Value); }
    FWinHandle(const FWinHandle&)=delete;
    FWinHandle& operator=(const FWinHandle&)=delete;
};
FString ProcessPath(HANDLE Process)
{
    WCHAR Path[32768];
    DWORD Count=UE_ARRAY_COUNT(Path);
    return Process&&QueryFullProcessImageNameW(Process,0,Path,&Count)?FString(Count,Path):FString();
}
TMap<uint32,uint32> ProcessParents()
{
    TMap<uint32,uint32> Result;
    FWinHandle Snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
    if(Snapshot.Value==INVALID_HANDLE_VALUE) return Result;
    PROCESSENTRY32W Entry{};
    Entry.dwSize=sizeof(Entry);
    if(Process32FirstW(Snapshot.Value,&Entry))
        do { Result.Add(Entry.th32ProcessID,Entry.th32ParentProcessID); } while(Process32NextW(Snapshot.Value,&Entry));
    return Result;
}
class FActivation final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    IActivateAudioInterfaceCompletionHandler,Microsoft::WRL::FtmBase>
{
public:
    FWinHandle Done{CreateEventW(nullptr,true,false,nullptr)};
    HRESULT Result=E_FAIL;
    ComPtr<IAudioClient> Client;
    IFACEMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation* Operation) override
    {
        ComPtr<IUnknown> Interface;
        if(SUCCEEDED(Operation->GetActivateResult(&Result,&Interface))&&SUCCEEDED(Result))
            Result=Interface.As(&Client);
        SetEvent(Done.Value);
        return S_OK;
    }
};
HRESULT DeviceEnumerator(ComPtr<IMMDeviceEnumerator>& Out)
{
    return CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&Out));
}
void SleepFor(double Seconds) { if(Seconds>0) FPlatformProcess::SleepNoStats(float(FMath::Min(Seconds,.01))); }
}

bool SameApplicationTree(uint32 A,uint32 B)
{
    if(!A||!B) return false;
    const auto Parents=ProcessParents();
    const auto IsAncestor=[&](uint32 Ancestor,uint32 Child){
        for(int32 Depth=0;Child&&Depth<64;++Depth)
        {
            if(Child==Ancestor) return true;
            Child=Parents.FindRef(Child);
        }
        return false;
    };
    return IsAncestor(A,B)||IsAncestor(B,A);
}

bool ProtectKey(const FString& Key,FString& Encrypted)
{
    Encrypted.Reset();
    if(Key.IsEmpty()) return true;
    FTCHARToUTF8 Bytes(*Key);
    DATA_BLOB Input{DWORD(Bytes.Length()),reinterpret_cast<BYTE*>(const_cast<ANSICHAR*>(Bytes.Get()))}, Output{};
    if(!CryptProtectData(&Input,L"VRMLiveCasting",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&Output)) return false;
    Encrypted=FBase64::Encode(Output.pbData,Output.cbData);
    LocalFree(Output.pbData);
    return true;
}
FString UnprotectKey(const FString& Encrypted)
{
    TArray<uint8> Bytes;
    if(Encrypted.IsEmpty()||!FBase64::Decode(Encrypted,Bytes)||Bytes.IsEmpty()) return {};
    DATA_BLOB Input{DWORD(Bytes.Num()),Bytes.GetData()}, Output{};
    if(!CryptUnprotectData(&Input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&Output)) return {};
    FUTF8ToTCHAR Decoded(reinterpret_cast<const ANSICHAR*>(Output.pbData),Output.cbData);
    const FString Result(Decoded.Length(),Decoded.Get());
    SecureZeroMemory(Output.pbData,Output.cbData);
    LocalFree(Output.pbData);
    return Result;
}

struct FAudioDevice
{
    explicit FAudioDevice(const FStudioAudioSource& Source):Target(Source.Target),Kind(Source.Kind){}
    FStudioAudioChoice Target;
    EStudioAudioKind Kind;
    FAtomicStop Quit{false};
    TFuture<void> Worker;
    mutable FCriticalSection Lock;
    TArray<float> Pending;
    FStudioAudioMeter Meter;
    float Gain=1;
    int32 Hold[2]{};
    void SetStatus(const TCHAR* Status,bool bClear=false)
    {
        FScopeLock Guard(&Lock);
        Meter.Status=Status;
        if(bClear) Pending.Reset();
    }
    void Run()
    {
        FComApartment COM;
        ComPtr<IAudioClient> Client;
        FWinHandle Process(Kind==EStudioAudioKind::Application?
            OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,false,Target.Pid):nullptr);
        WAVEFORMATEX AppFormat{};
        WAVEFORMATEX* Format=nullptr;
        struct FFreeFormat { WAVEFORMATEX* Value=nullptr; ~FFreeFormat(){ CoTaskMemFree(Value); } } Owned;
        HRESULT Hr=COM.Result;
        DWORD Flags=0;
        if(SUCCEEDED(Hr)&&Kind==EStudioAudioKind::Application)
        {
            if(!Process.Value||!ProcessPath(Process.Value).Equals(Target.Selector,ESearchCase::IgnoreCase))
            {
                SetStatus(TEXT("应用已离线，请重新选择"),true);
                return;
            }
            const auto Handler=Microsoft::WRL::Make<FActivation>();
            if(!Handler||!Handler->Done.Value){ SetStatus(TEXT("无法初始化应用收音"),true); return; }
            AUDIOCLIENT_ACTIVATION_PARAMS Params{};
            Params.ActivationType=AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
            Params.ProcessLoopbackParams.TargetProcessId=Target.Pid;
            Params.ProcessLoopbackParams.ProcessLoopbackMode=PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
            PROPVARIANT Variant{};
            Variant.vt=VT_BLOB;
            Variant.blob.cbSize=sizeof(Params);
            Variant.blob.pBlobData=reinterpret_cast<BYTE*>(&Params);
            ComPtr<IActivateAudioInterfaceAsyncOperation> Operation;
            Hr=ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,__uuidof(IAudioClient),&Variant,Handler.Get(),&Operation);
            if(SUCCEEDED(Hr))
            {
                Hr=E_FAIL;
                for(int i=0;i<60&&!Quit.load();++i)
                    if(WaitForSingleObject(Handler->Done.Value,50)==WAIT_OBJECT_0)
                    {
                        Hr=Handler->Result;
                        Client=Handler->Client;
                        break;
                    }
            }
            AppFormat.wFormatTag=WAVE_FORMAT_PCM;
            AppFormat.nChannels=2;
            AppFormat.nSamplesPerSec=44100;
            AppFormat.wBitsPerSample=16;
            AppFormat.nBlockAlign=4;
            AppFormat.nAvgBytesPerSec=176400;
            Format=&AppFormat;
            Flags=AUDCLNT_STREAMFLAGS_LOOPBACK|AUDCLNT_STREAMFLAGS_EVENTCALLBACK|AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM;
        }
        else if(SUCCEEDED(Hr))
        {
            ComPtr<IMMDeviceEnumerator> Enumerator;
            ComPtr<IMMDevice> Device;
            Hr=DeviceEnumerator(Enumerator);
            if(SUCCEEDED(Hr)) Hr=Enumerator->GetDevice(*Target.Selector,&Device);
            if(SUCCEEDED(Hr)) Hr=Device->Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,&Client);
            if(SUCCEEDED(Hr)) Hr=Client->GetMixFormat(&Owned.Value);
            Format=Owned.Value;
            if(Kind==EStudioAudioKind::Desktop) Flags=AUDCLNT_STREAMFLAGS_LOOPBACK;
        }
        if(Quit.load()) return;
        if(FAILED(Hr)||!Client||!Format)
        {
            SetStatus(TEXT("设备不可用 · 请重新选择"),true);
            return;
        }
        uint16 Tag=Format->wFormatTag;
        uint32 ChannelMask=0;
        if(Tag==WAVE_FORMAT_EXTENSIBLE&&Format->cbSize>=22)
        {
            const auto* Ext=reinterpret_cast<WAVEFORMATEXTENSIBLE*>(Format);
            Tag=uint16(Ext->SubFormat.Data1);
            ChannelMask=Ext->dwChannelMask;
        }
        const int32 Bits=Format->wBitsPerSample;
        const int32 Count=Format->nChannels;
        if(Count<1||Count>32||Format->nSamplesPerSec<8000||Format->nSamplesPerSec>384000||
            Format->nBlockAlign!=Count*(Bits/8)||
            !((Tag==WAVE_FORMAT_IEEE_FLOAT&&Bits==32)||(Tag==WAVE_FORMAT_PCM&&(Bits==16||Bits==24||Bits==32))))
        { SetStatus(TEXT("不支持此设备的音频格式"),true); return; }
        AVChannelLayout Input{}, Stereo=AV_CHANNEL_LAYOUT_STEREO;
        if(!ChannelMask||av_channel_layout_from_mask(&Input,ChannelMask)<0||Input.nb_channels!=Count)
        { av_channel_layout_uninit(&Input); av_channel_layout_default(&Input,Count); }
        struct FResampler { SwrContext* Context=nullptr; ~FResampler(){ swr_free(&Context); } } Resample;
        const int32 InputRate=Format->nSamplesPerSec;
        const int32 ResampleResult=swr_alloc_set_opts2(&Resample.Context,&Stereo,AV_SAMPLE_FMT_FLT,Rate,&Input,
            AV_SAMPLE_FMT_FLT,InputRate,0,nullptr);
        av_channel_layout_uninit(&Input);
        if(ResampleResult<0||swr_init(Resample.Context)<0)
        { SetStatus(TEXT("无法转换音频格式"),true); return; }
        FWinHandle Wake(Kind==EStudioAudioKind::Application?CreateEventW(nullptr,false,false,nullptr):nullptr);
        Hr=Client->Initialize(AUDCLNT_SHAREMODE_SHARED,Flags,0,0,Format,nullptr);
        if(SUCCEEDED(Hr)&&(Flags&AUDCLNT_STREAMFLAGS_EVENTCALLBACK))
            Hr=Wake.Value?Client->SetEventHandle(Wake.Value):E_FAIL;
        ComPtr<IAudioCaptureClient> Capture;
        if(SUCCEEDED(Hr)) Hr=Client->GetService(IID_PPV_ARGS(&Capture));
        if(SUCCEEDED(Hr)) Hr=Client->Start();
        if(FAILED(Hr)){ SetStatus(TEXT("无法打开收音 · 请检查设备及隐私权限"),true); return; }
        SetStatus(TEXT("正在采集"));
        TArray<float> Decoded, Converted;
        while(!Quit.load())
        {
            if(Process.Value&&WaitForSingleObject(Process.Value,0)!=WAIT_TIMEOUT) break;
            UINT32 Available=0;
            Hr=Capture->GetNextPacketSize(&Available);
            if(FAILED(Hr)) break;
            if(!Available)
            {
                if(Wake.Value) WaitForSingleObject(Wake.Value,10); else SleepFor(.004);
                continue;
            }
            BYTE* Data=nullptr;
            UINT32 Frames=0;
            DWORD PacketFlags=0;
            Hr=Capture->GetBuffer(&Data,&Frames,&PacketFlags,nullptr,nullptr);
            if(FAILED(Hr)) break;
            if(Frames==0) continue;
            if(Frames>uint32(InputRate))
            { Capture->ReleaseBuffer(Frames); continue; }
            Decoded.SetNumUninitialized(int32(Frames)*Count,EAllowShrinking::No);
            if(!Data||(PacketFlags&AUDCLNT_BUFFERFLAGS_SILENT)) FMemory::Memzero(Decoded.GetData(),Decoded.Num()*sizeof(float));
            else for(int32 I=0;I<Decoded.Num();++I)
            {
                float V=0;
                if(Tag==WAVE_FORMAT_IEEE_FLOAT) FMemory::Memcpy(&V,Data+4*I,4);
                else if(Bits==16) { int16 N; FMemory::Memcpy(&N,Data+2*I,2); V=N/32768.f; }
                else if(Bits==24) { const auto* P=Data+3*I; V=((int32(P[2])<<24)|(int32(P[1])<<16)|(int32(P[0])<<8))/2147483648.f; }
                else { int32 N; FMemory::Memcpy(&N,Data+4*I,4); V=N/2147483648.f; }
                Decoded[I]=FMath::IsFinite(V)?FMath::Clamp(V,-1.f,1.f):0.f;
            }
            if(FAILED(Capture->ReleaseBuffer(Frames))) break;
            // A tiny bounded ratio correction absorbs independent hardware clock drift.
            int32 Buffered;
            { FScopeLock Guard(&Lock); Buffered=Pending.Num()/Channels; }
            if(Buffered>2*Samples) swr_set_compensation(Resample.Context,-8,Rate/2);
            else if(Buffered<Samples/2) swr_set_compensation(Resample.Context,8,Rate/2);
            const int32 Capacity=swr_get_out_samples(Resample.Context,Frames);
            if(Capacity<1||Capacity>Rate*2) continue;
            Converted.SetNumUninitialized(Capacity*Channels,EAllowShrinking::No);
            const uint8* In[]={reinterpret_cast<const uint8*>(Decoded.GetData())};
            uint8* Out[]={reinterpret_cast<uint8*>(Converted.GetData())};
            const int32 Got=swr_convert(Resample.Context,Out,Capacity,In,Frames);
            if(Got>0)
            {
                FScopeLock Guard(&Lock);
                const int32 Max=3*Samples*Channels;
                const int32 Keep=FMath::Min(Got*Channels,Max);
                const int32 Drop=Pending.Num()+Keep-Max;
                if(Drop>0) Pending.RemoveAt(0,Drop,EAllowShrinking::No);
                Pending.Append(Converted.GetData()+Got*Channels-Keep,Keep);
            }
        }
        Client->Stop();
        SetStatus(Kind==EStudioAudioKind::Application?TEXT("应用已离线，请重新选择"):TEXT("设备已离线，请重新选择"),true);
    }
};

FAudioMixer::FAudioMixer(TSharedRef<FMediaBus,ESPMode::ThreadSafe> In):Bus(In)
{
    Mixer=Async(EAsyncExecution::Thread,[this]{Run();});
}
FAudioMixer::~FAudioMixer()
{
    Quit.store(true);
    Mixer.Wait();
    for(auto& Pair:Devices){ Pair.Value->Quit.store(true); Retired.Add(Pair.Value); }
    for(auto& Device:Retired) if(Device->Worker.IsValid()) Device->Worker.Wait();
}
void FAudioMixer::Apply(const FStudioAudioSource& Source,bool Restart)
{
    if(Restart||!Source.bEnabled) Remove(Source.Id);
    if(!Source.bEnabled) return;
    FScopeLock Guard(&Lock);
    auto& Device=Devices.FindOrAdd(Source.Id);
    const bool New=!Device;
    if(New) Device=MakeShared<FAudioDevice,ESPMode::ThreadSafe>(Source);
    {
        FScopeLock DeviceLock(&Device->Lock);
        Device->Gain=Source.bMuted||Source.bOff?0:FMath::Pow(10.f,Source.GainDb/20.f);
        if(New) Device->Meter.Status=TEXT("正在打开…");
    }
    if(New)
    {
        auto* Raw=Device.Get();
        Device->Worker=Async(EAsyncExecution::Thread,[Raw]{ Raw->Run(); });
    }
}
void FAudioMixer::Remove(FGuid Id)
{
    FScopeLock Guard(&Lock);
    if(auto* Device=Devices.Find(Id))
    {
        (*Device)->Quit.store(true);
        Retired.Add(*Device);
        Devices.Remove(Id);
    }
}
FStudioAudioMeter FAudioMixer::Meter(FGuid Id) const
{
    FScopeLock Guard(&Lock);
    if(auto* Device=Devices.Find(Id))
    {
        FScopeLock DeviceLock(&(*Device)->Lock);
        return (*Device)->Meter;
    }
    FStudioAudioMeter Result;
    Result.Status=TEXT("未启用");
    return Result;
}
void FAudioMixer::Run()
{
    constexpr double BlockSeconds=double(Samples)/Rate;
    int64 Next=int64(FPlatformTime::Seconds()/BlockSeconds);
    float Limiter=1.f;
    while(!Quit.load())
    {
        const double Now=FPlatformTime::Seconds();
        const auto Current=int64(Now/BlockSeconds);
        if(Current<Next){ SleepFor(Next*BlockSeconds-Now); continue; }
        if(Current-Next>3) Next=Current;
        FAudioBlock Mixed;
        Mixed.Number=Next++;
        {
            FScopeLock Guard(&Lock);
            Retired.RemoveAll([](const auto& Device){return Device->Worker.IsReady();});
            for(const auto& Pair:Devices)
            {
                auto& Device=*Pair.Value;
                FScopeLock DeviceLock(&Device.Lock);
                const int32 N=FMath::Min(Device.Pending.Num(),Samples*Channels);
                float Peak[2]{};
                for(int32 I=0;I<N;++I)
                {
                    const float Value=Device.Pending[I]*Device.Gain;
                    Mixed.Data[I]+=Value;
                    Peak[I%2]=FMath::Max(Peak[I%2],FMath::Abs(Value));
                }
                Device.Pending.RemoveAt(0,N,EAllowShrinking::No);
                auto& M=Device.Meter;
                M.Left=FMath::Max(Peak[0],M.Left*.83f);
                M.Right=FMath::Max(Peak[1],M.Right*.83f);
                float* Held[]={&M.HoldLeft,&M.HoldRight};
                for(int I=0;I<2;++I)
                {
                    if(Peak[I]>=*Held[I]){ *Held[I]=Peak[I]; Device.Hold[I]=32; }
                    else if(--Device.Hold[I]<=0){ *Held[I]*=.94f; Device.Hold[I]=0; }
                }
            }
        }
        float Peak=0;
        for(float V:Mixed.Data) Peak=FMath::Max(Peak,FMath::Abs(V));
        const float Safe=.98f/FMath::Max(.98f,Peak);
        Limiter=FMath::Min(Safe,Limiter+.025f);
        for(float& V:Mixed.Data) V*=Limiter;
        if(Bus->bStreaming.load())
        {
            FScopeLock Guard(&Bus->Lock);
            if(Bus->Audio.Num()>=48) Bus->Audio.RemoveAt(0,1,EAllowShrinking::No);
            Bus->Audio.Add(MoveTemp(Mixed));
        }
    }
}
}

bool FStudioLive::SupportsApplications()
{
    static const bool Supported=[]{
        using FRealVersion=LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
        auto Query=reinterpret_cast<FRealVersion>(FPlatformProcess::GetDllExport(GetModuleHandleW(L"ntdll.dll"),TEXT("RtlGetVersion")));
        RTL_OSVERSIONINFOW Version{};
        Version.dwOSVersionInfoSize=sizeof(Version);
        return Query&&Query(&Version)==0&&Version.dwBuildNumber>=22000;
    }();
    return Supported;
}
TArray<FStudioAudioChoice> FStudioLive::Choices(EStudioAudioKind Kind)
{
    using namespace StudioLiveInternal;
    TArray<FStudioAudioChoice> Result;
    if(Kind==EStudioAudioKind::Application)
    {
        if(!SupportsApplications()) return Result;
        TSet<uint32> Seen;
        for(const auto& Choice:FStudioWindowCapture::Choices())
        {
            if(!Choice.Pid||Choice.Pid==GetCurrentProcessId()||Seen.Contains(Choice.Pid)) continue;
            FWinHandle Process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,false,Choice.Pid));
            FString Path=ProcessPath(Process.Value);
            if(Path.IsEmpty()) continue;
            Seen.Add(Choice.Pid);
            Result.Add({MoveTemp(Path),Choice.Label().ToString(),Choice.Pid});
        }
    }
    else
    {
        FComApartment COM;
        if(FAILED(COM.Result)&&COM.Result!=RPC_E_CHANGED_MODE) return Result;
        ComPtr<IMMDeviceEnumerator> Enumerator;
        ComPtr<IMMDeviceCollection> Devices;
        if(FAILED(DeviceEnumerator(Enumerator))||FAILED(Enumerator->EnumAudioEndpoints(
            Kind==EStudioAudioKind::Input?eCapture:eRender,DEVICE_STATE_ACTIVE,&Devices))) return Result;
        UINT Count=0;
        Devices->GetCount(&Count);
        static const PROPERTYKEY Friendly={{0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}},14};
        for(UINT I=0;I<Count;++I)
        {
            ComPtr<IMMDevice> Device;
            LPWSTR Id=nullptr;
            if(FAILED(Devices->Item(I,&Device))||FAILED(Device->GetId(&Id))) continue;
            FString Selector=Id;
            CoTaskMemFree(Id);
            FString Label=Selector;
            ComPtr<IPropertyStore> Properties;
            PROPVARIANT Value{};
            if(SUCCEEDED(Device->OpenPropertyStore(STGM_READ,&Properties))&&
                SUCCEEDED(Properties->GetValue(Friendly,&Value))&&Value.vt==VT_LPWSTR) Label=Value.pwszVal;
            PropVariantClear(&Value);
            Result.Add({MoveTemp(Selector),MoveTemp(Label)});
        }
    }
    Result.Sort([](const auto& A,const auto& B){return A.Label<B.Label;});
    return Result;
}
