#include "StudioWindowCapture.h"
#include "Engine/Texture2D.h"
#include "Misc/Paths.h"
#include "RenderResource.h"
#include "RHICommandList.h"
#include "UObject/StrongObjectPtr.h"
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/AllowWindowsPlatformAtomics.h"
#include <d3d11.h>
#include <dwmapi.h>
#include <roapi.h>
#include <shellapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include "Windows/HideWindowsPlatformAtomics.h"
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
using namespace winrt;
using namespace winrt::Windows::Graphics;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;

bool AllowedWindow(HWND Window,uint32* Pid=nullptr)
{
    DWORD Process=0;
    if(!::IsWindowVisible(Window)||!::GetWindowThreadProcessId(Window,&Process)||Process==::GetCurrentProcessId()
       ||Window==::GetShellWindow()||(::GetWindowLongPtrW(Window,GWL_EXSTYLE)&WS_EX_TOOLWINDOW)) return false;
    if(Pid) *Pid=Process;
    return true;
}

bool IsCloaked(HWND Window)
{
    DWORD Cloaked=0;
    return SUCCEEDED(::DwmGetWindowAttribute(Window,DWMWA_CLOAKED,&Cloaked,sizeof(Cloaked)))&&Cloaked!=0;
}

TArray<uint8> AppIcon(const WCHAR* Path)
{
    SHFILEINFOW File={};
    if(!::SHGetFileInfoW(Path,0,&File,sizeof(File),SHGFI_ICON|SHGFI_SMALLICON)||!File.hIcon) return {};
    auto Dc=::CreateCompatibleDC(nullptr);
    BITMAPINFO Info={};
    Info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth=16; Info.bmiHeader.biHeight=-16;
    Info.bmiHeader.biPlanes=1; Info.bmiHeader.biBitCount=32; Info.bmiHeader.biCompression=BI_RGB;
    void* Bits=nullptr;
    auto Bitmap=::CreateDIBSection(Dc,&Info,DIB_RGB_COLORS,&Bits,nullptr,0);
    TArray<uint8> Pixels;
    if(Dc&&Bitmap&&Bits)
    {
        const auto Before=::SelectObject(Dc,Bitmap);
        constexpr int32 Bytes=16*16*4;
        FMemory::Memzero(Bits,Bytes);
        if(::DrawIconEx(Dc,0,0,File.hIcon,16,16,0,nullptr,DI_NORMAL))
        {
            Pixels.Append(static_cast<uint8*>(Bits),Bytes);
            bool bAlpha=false;
            for(int32 I=3;I<Bytes;I+=4) bAlpha|=Pixels[I]!=0;
            if(!bAlpha) for(int32 I=3;I<Bytes;I+=4) Pixels[I]=255;
        }
        ::SelectObject(Dc,Before);
    }
    if(Bitmap) ::DeleteObject(Bitmap);
    if(Dc) ::DeleteDC(Dc);
    ::DestroyIcon(File.hIcon);
    return Pixels;
}

struct FWindowList { TArray<FStudioWindowChoice> Choices; bool bIcons; };

BOOL CALLBACK CollectWindow(HWND Window,LPARAM Data)
{
    auto& List=*reinterpret_cast<FWindowList*>(Data);
    FStudioWindowChoice Choice;
    if(!AllowedWindow(Window,&Choice.Pid)||IsCloaked(Window)) return 1;
    WCHAR Title[512]={};
    if(!::GetWindowTextW(Window,Title,UE_ARRAY_COUNT(Title))) return 1;
    Choice.Handle=reinterpret_cast<UPTRINT>(Window);
    Choice.Title=Title;
    if(HANDLE Process=::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,0,Choice.Pid))
    {
        WCHAR Path[4096]={};
        DWORD Size=UE_ARRAY_COUNT(Path);
        if(::QueryFullProcessImageNameW(Process,0,Path,&Size))
        {
            Choice.App=FPaths::GetCleanFilename(Path);
            if(List.bIcons) Choice.IconBGRA=AppIcon(Path);
        }
        ::CloseHandle(Process);
    }
    List.Choices.Add(MoveTemp(Choice));
    return 1;
}

BOOL CALLBACK CollectDisplay(HMONITOR Monitor,HDC,LPRECT,LPARAM Data)
{
    MONITORINFOEXW Info={};
    Info.cbSize=sizeof(Info);
    if(!::GetMonitorInfoW(Monitor,&Info)) return 1;
    auto& Choices=*reinterpret_cast<TArray<FStudioWindowChoice>*>(Data);
    FStudioWindowChoice Choice;
    Choice.Handle=reinterpret_cast<UPTRINT>(Monitor);
    Choice.bDisplay=true;
    FString Number=Info.szDevice;
    Number.RemoveFromStart(TEXT("\\\\.\\DISPLAY"));
    Choice.Title=FString::Printf(TEXT("屏幕 %s%s"),*Number,(Info.dwFlags&MONITORINFOF_PRIMARY)?TEXT("（主屏幕）"):TEXT(""));
    Choice.App=FString::Printf(TEXT("%ld × %ld"),Info.rcMonitor.right-Info.rcMonitor.left,Info.rcMonitor.bottom-Info.rcMonitor.top);
    if(Info.dwFlags&MONITORINFOF_PRIMARY) Choices.Insert(MoveTemp(Choice),0);
    else Choices.Add(MoveTemp(Choice));
    return 1;
}

bool ValidSize(SizeInt32 Size)
{
    return Size.Width>0&&Size.Height>0&&Size.Width<=4096&&Size.Height<=4096;
}

struct FSignals
{
    TAtomic<bool> Closed{false};
    TAtomic<bool> CopyPending{false};
};

struct FBinding
{
    HWND Window=nullptr;
    HMONITOR Display=nullptr;
    DWORD Process=0;
    GraphicsCaptureItem Item{nullptr};
    GraphicsCaptureItem::Closed_revoker Closed;
    TSharedRef<FSignals,ESPMode::ThreadSafe> Signals=MakeShared<FSignals,ESPMode::ThreadSafe>();
    Direct3D11CaptureFramePool Pool{nullptr};
    GraphicsCaptureSession Session{nullptr};
    TStrongObjectPtr<UTexture2D> Texture;
    SizeInt32 PoolSize{};
    double NextSample=0,StartTime=0;
    bool bHasFrame=false,bUsed=false,bCursor=false,bFailed=false;

    void Pause()
    {
        // Stop capture immediately; the in-flight command holds the frame and pool until submitted.
        if(Session) try { Session.Close(); } catch(const hresult_error&) {}
        if(Pool&&!Signals->CopyPending.Load()) try { Pool.Close(); } catch(const hresult_error&) {}
        Session=nullptr;
        Pool=nullptr;
        Texture.Reset();
        bHasFrame=false;
        NextSample=0;
    }

    ~FBinding(){ Closed.revoke(); Pause(); }
};
}

struct FStudioWindowCapture::FImpl
{
    TMap<FGuid,TUniquePtr<FBinding>> Bindings;
    IDirect3DDevice Device{nullptr};
    com_ptr<ID3D11DeviceContext> Context;
    bool bUninitialize=false,bCursorSetting=false;

    bool Initialize(FString& OutError)
    {
        if(Device) return true;
        OutError=TEXT("此系统无法使用画面捕捉（需要 Windows 10 1903+ 和 DirectX 11）");
        if(!GDynamicRHI||RHIGetInterfaceType()!=ERHIInterfaceType::D3D11) return false;
        try
        {
            if(!bUninitialize)
            {
                const HRESULT Hr=::RoInitialize(RO_INIT_SINGLETHREADED);
                if(Hr!=RPC_E_CHANGED_MODE) { check_hresult(Hr); bUninitialize=true; }
            }
            if(!GraphicsCaptureSession::IsSupported()) return false;
            auto* Native=static_cast<ID3D11Device*>(GDynamicRHI->RHIGetNativeDevice());
            if(!Native) return false;
            com_ptr<IDXGIDevice> Dxgi;
            check_hresult(Native->QueryInterface(Dxgi.put()));
            com_ptr<::IInspectable> Wrapped;
            check_hresult(::CreateDirect3D11DeviceFromDXGIDevice(Dxgi.get(),Wrapped.put()));
            bCursorSetting=winrt::Windows::Foundation::Metadata::ApiInformation::IsPropertyPresent(
                L"Windows.Graphics.Capture.GraphicsCaptureSession",L"IsCursorCaptureEnabled");
            Native->GetImmediateContext(Context.put());
            Device=Wrapped.as<IDirect3DDevice>();
            return true;
        }
        catch(const hresult_error&) { return false; }
    }

    ~FImpl()
    {
        Bindings.Empty(); Device=nullptr; Context=nullptr;
        if(bUninitialize) ::RoUninitialize();
    }
};

FStudioWindowCapture::FStudioWindowCapture():Impl(MakeUnique<FImpl>()){}
FStudioWindowCapture::~FStudioWindowCapture()=default;

TArray<FStudioWindowChoice> FStudioWindowCapture::Choices(bool bIcons)
{
    FWindowList List{{},bIcons};
    ::EnumWindows(&CollectWindow,reinterpret_cast<LPARAM>(&List));
    List.Choices.Sort([](const auto& A,const auto& B){ return A.Title.Compare(B.Title,ESearchCase::IgnoreCase)<0; });
    return MoveTemp(List.Choices);
}

TArray<FStudioWindowChoice> FStudioWindowCapture::Displays()
{
    TArray<FStudioWindowChoice> Choices;
    ::EnumDisplayMonitors(nullptr,nullptr,&CollectDisplay,reinterpret_cast<LPARAM>(&Choices));
    return Choices;
}

bool FStudioWindowCapture::Select(FGuid Key,const FStudioWindowChoice& Choice,FString& OutError)
{
    const HWND Window=Choice.bDisplay?nullptr:reinterpret_cast<HWND>(Choice.Handle);
    const HMONITOR Display=Choice.bDisplay?reinterpret_cast<HMONITOR>(Choice.Handle):nullptr;
    uint32 Pid=0;
    if(Choice.bDisplay)
    {
        const auto Available=Displays();
        if(!Available.ContainsByPredicate([&Choice](const auto& D){return D.Handle==Choice.Handle&&D.Title==Choice.Title&&D.App==Choice.App;}))
        { OutError=TEXT("屏幕已变化，请重新打开列表"); return false; }
    }
    else
    {
        WCHAR Title[512]={};
        if(!AllowedWindow(Window,&Pid)||Pid!=Choice.Pid||!::GetWindowTextW(Window,Title,UE_ARRAY_COUNT(Title))||Choice.Title!=Title)
        { OutError=TEXT("窗口已变化，请重新打开列表"); return false; }
    }
    if(!Impl->Initialize(OutError)) return false;
    try
    {
        auto Binding=MakeUnique<FBinding>();
        Binding->Window=Window;
        Binding->Display=Display;
        Binding->Process=Pid;
        const auto Factory=get_activation_factory<GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
        check_hresult(Display?Factory->CreateForMonitor(Display,guid_of<GraphicsCaptureItem>(),put_abi(Binding->Item)):
            Factory->CreateForWindow(Window,guid_of<GraphicsCaptureItem>(),put_abi(Binding->Item)));
        Binding->Closed=Binding->Item.Closed(auto_revoke,[Signals=Binding->Signals](auto&&,auto&&){
            Signals->Closed.Store(true);
        });
        Impl->Bindings.Add(Key,MoveTemp(Binding));
        OutError.Reset();
        return true;
    }
    catch(const hresult_error&) { OutError=Choice.bDisplay?TEXT("无法捕捉所选屏幕"):TEXT("无法捕捉所选窗口，请选择其他普通应用窗口"); return false; }
}

void FStudioWindowCapture::BeginFrame()
{
    for(const auto& Entry:Impl->Bindings) Entry.Value->bUsed=false;
}

UTexture2D* FStudioWindowCapture::Frame(FGuid Key,bool bDisplay,bool bCursor,FString& Status,bool& bChanged)
{
    auto* Found=Impl->Bindings.Find(Key);
    const TCHAR* Kind=bDisplay?TEXT("屏幕"):TEXT("窗口");
    if(!Found) { Status=FString::Printf(TEXT("未连接 · 请选择%s"),Kind); return nullptr; }
    auto& B=**Found;
    B.bUsed=true;
    DWORD Process=0;
    MONITORINFO Monitor={sizeof(MONITORINFO)};
    if(B.Signals->Closed.Load()||(B.Display?!::GetMonitorInfoW(B.Display,&Monitor):
        (!::GetWindowThreadProcessId(B.Window,&Process)||Process!=B.Process)))
    {
        Status=bDisplay?TEXT("屏幕已断开 · 请选择屏幕"):TEXT("窗口已关闭 · 请选择窗口");
        Impl->Bindings.Remove(Key);
        return nullptr;
    }
    if(B.Window&&(::IsIconic(B.Window)||!::IsWindowVisible(B.Window)||IsCloaked(B.Window)))
    {
        Status=TEXT("窗口不可见 · 已暂停");
        B.Pause();
        return nullptr;
    }
    if(B.bFailed) { Status=FString::Printf(TEXT("捕捉失败 · 请重新选择%s"),Kind); return nullptr; }
    const double Now=FPlatformTime::Seconds();
    try
    {
        if(!B.Session)
        {
            B.PoolSize=B.Item.Size();
            if(!ValidSize(B.PoolSize)) { Status=TEXT("尺寸超限 · 最大 4096 × 4096"); return nullptr; }
            if(B.Signals->CopyPending.Load()) return nullptr;
            B.Pool=Direct3D11CaptureFramePool::CreateFreeThreaded(Impl->Device,DirectXPixelFormat::B8G8R8A8UIntNormalized,3,B.PoolSize);
            B.Session=B.Pool.CreateCaptureSession(B.Item);
            if(Impl->bCursorSetting) B.Session.IsCursorCaptureEnabled(bCursor);
            B.bCursor=bCursor;
            B.Session.StartCapture();
            B.StartTime=Now;
        }
        if(B.bCursor!=bCursor)
        {
            if(Impl->bCursorSetting) B.Session.IsCursorCaptureEnabled(bCursor);
            B.bCursor=bCursor;
        }
        if(Now>=B.NextSample&&!B.Signals->CopyPending.Load())
        {
            B.NextSample+=1./30.;
            if(B.NextSample<=Now) B.NextSample=Now+1./30.;
            auto Latest=B.Pool.TryGetNextFrame();
            for(int i=0;Latest&&i<2;++i)
            {
                auto Next=B.Pool.TryGetNextFrame();
                if(!Next) break;
                Latest=MoveTemp(Next);
            }
            if(Latest)
            {
                const SizeInt32 Size=Latest.ContentSize();
                if(Size.Width!=B.PoolSize.Width||Size.Height!=B.PoolSize.Height)
                {
                    B.Pause(); // Restart with the new extent, without showing stale pixels.
                    Status=TEXT("尺寸变化 · 等待画面");
                    return nullptr;
                }
                if(!B.Texture)
                {
                    B.Texture.Reset(UTexture2D::CreateTransient(Size.Width,Size.Height,PF_B8G8R8A8));
                    if(!B.Texture) { B.Pause(); B.bFailed=true; return nullptr; }
                    B.Texture->SRGB=true;
                    B.Texture->AddressX=B.Texture->AddressY=TA_Clamp;
                    B.Texture->UpdateResource();
                }
                auto Access=Latest.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
                com_ptr<ID3D11Texture2D> Source;
                check_hresult(Access->GetInterface(__uuidof(ID3D11Texture2D),Source.put_void()));
                B.Signals->CopyPending.Store(true);
                ENQUEUE_RENDER_COMMAND(StudioWindowFrame)(
                    [Resource=B.Texture->GetResource(),Source=MoveTemp(Source),Context=Impl->Context,Latest=MoveTemp(Latest),Pool=B.Pool,
                     Signals=B.Signals,Size](FRHICommandListImmediate& Cmd) mutable {
                        FTextureRHIRef Dest=Resource->GetTextureRHI();
                        if(!Dest) { Signals->CopyPending.Store(false); return; }
                        Cmd.Transition(FRHITransitionInfo(Dest,ERHIAccess::Unknown,ERHIAccess::CopyDest));
                        Cmd.EnqueueLambda([Dest,Source=MoveTemp(Source),Context=MoveTemp(Context),Latest=MoveTemp(Latest),Pool=MoveTemp(Pool),Signals,Size]
                            (FRHICommandListBase&) mutable {
                            auto* Native=static_cast<ID3D11Texture2D*>(Dest->GetNativeResource());
                            const D3D11_BOX Box{0,0,0,UINT(Size.Width),UINT(Size.Height),1};
                            if(Native) Context->CopySubresourceRegion(Native,0,0,0,0,Source.get(),0,&Box);
                            Latest=nullptr;
                            Signals->CopyPending.Store(false);
                            Pool=nullptr;
                        });
                        Cmd.Transition(FRHITransitionInfo(Dest,ERHIAccess::CopyDest,ERHIAccess::SRVMask));
                    });
                B.bHasFrame=true;
                bChanged=true;
            }
        }
        Status=B.bHasFrame?(Impl->bCursorSetting?TEXT("捕捉中"):TEXT("捕捉中 · 系统不支持切换指针")):
            (Now-B.StartTime<3?TEXT("等待首帧…"):TEXT("未收到画面 · 检查系统是否允许捕捉"));
        return B.bHasFrame?B.Texture.Get():nullptr;
    }
    catch(const hresult_error&)
    {
        B.Pause(); B.bFailed=true;
        Status=FString::Printf(TEXT("捕捉中断 · 请重新选择%s"),Kind);
        return nullptr;
    }
}

void FStudioWindowCapture::EndFrame(TFunctionRef<bool(FGuid)> KeepInactive)
{
    for(auto It=Impl->Bindings.CreateIterator();It;++It)
    {
        if(It.Value()->bUsed) continue;
        if(It.Value()->Signals->Closed.Load()||!KeepInactive(It.Key())) It.RemoveCurrent();
        else if(It.Value()->Session) It.Value()->Pause();
    }
}
