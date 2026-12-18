#include "StudioMode.h"
#include "StudioWindowCapture.h"
#include "StudioLive.h"
#include "Algo/Count.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "ImageUtils.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "HAL/PlatformMemory.h"
#include "Widgets/Input/SButton.h"
#include "Windows/WindowsHWrapper.h"
#include <webp/encode.h>

void AStudioMode::TestStreamOutput()
{
    if(StreamTestStage<0) return;
    const auto Finish=[this](bool Passed,const FString& Extra){
        if(Live) Live->Stop();
        FFileHelper::SaveStringToFile(FString::Printf(TEXT("passed=%d %s\n"),Passed,*Extra),
            *(FPaths::ProjectSavedDir()/TEXT("Studio-stream.txt")));
        StreamTestStage=-1;
        FPlatformMisc::RequestExitWithStatus(false,Passed?0:1);
    };
    const double Now=FPlatformTime::Seconds();
    if(!StreamTestStart) StreamTestStart=Now;
    FString AudioToken;
    FParse::Value(FCommandLine::Get(),TEXT("StudioTestAudioToken="),AudioToken);
    if(!StreamTestStage)
    {
        if(!AudioToken.IsEmpty()&&!bStreamTestMixed)
        {
            if(Now-StreamTestStart>12){Finish(false,TEXT("synthetic application audio was not captured"));return;}
            if(!StreamAudioB.IsValid())
            {
                const auto Choices=FStudioLive::Choices(EStudioAudioKind::Application);
                const auto* A=Choices.FindByPredicate([&](const auto& C){return C.Label.Contains(AudioToken+TEXT("-A"));});
                const auto* B=Choices.FindByPredicate([&](const auto& C){return C.Label.Contains(AudioToken+TEXT("-B"));});
                if(!A||!B) return;
                FString Reason;
                FStudioAudioSource First;
                First.Id=StreamAudioA=FGuid::NewGuid();
                First.Kind=EStudioAudioKind::Application;
                First.Name=TEXT("测试应用 A");
                First.bEnabled=true;
                First.Target=*A;
                auto Second=First;
                Second.Id=StreamAudioB=FGuid::NewGuid();
                Second.Name=TEXT("测试应用 B");
                Second.Target=*B;
                if(!Live->SetSource(First,false,Reason)||!Live->SetSource(Second,false,Reason))
                { Finish(false,Reason); return; }
                First.Id=FGuid::NewGuid();
                if(Live->SetSource(First,false,Reason)||!Live->Conflicts(EStudioAudioKind::Desktop))
                { Finish(false,TEXT("audio source deduplication failed")); return; }
                RefreshAudioRows();
            }
            const auto A=Live->Meter(StreamAudioA),B=Live->Meter(StreamAudioB);
            if(A.Left<.004f||B.Left<.004f) return;
            bStreamTestMixed=true;
        }
        int32 Port=0,Height=1080,Fps=30;
        FParse::Value(FCommandLine::Get(),TEXT("StudioTestStreamPort="),Port);
        FParse::Value(FCommandLine::Get(),TEXT("StudioTestStreamHeight="),Height);
        FParse::Value(FCommandLine::Get(),TEXT("StudioTestStreamFps="),Fps);
        if(Port<1024||Port>65535){ Finish(false,TEXT("missing local test port")); return; }
        FStudioStreamSettings S;
        S.Server=FString::Printf(TEXT("%s://localhost:%d/live"),
            FParse::Param(FCommandLine::Get(),TEXT("StudioTestStreamTls"))?TEXT("rtmps"):TEXT("rtmp"),Port);
        S.Key=TEXT("fixture");
        S.Height=Height;
        S.Fps=Fps;
        FString Error;
        if(!Live->SetSettings(S,Error)||!Live->Start(Error)){ Finish(false,Error); return; }
        StreamTestStart=Now;
        StreamTestStage=1;
        return;
    }
    const auto State=Live->Status();
    const bool Reconnect=FParse::Param(FCommandLine::Get(),TEXT("StudioTestReconnect"));
    int32 Requested=6;
    FParse::Value(FCommandLine::Get(),TEXT("StudioTestStreamSeconds="),Requested);
    const int32 Duration=FMath::Clamp(Requested,4,1800);
    if(State.State==EStudioLiveState::Failed){ Finish(false,State.Error); return; }
    if(Now-StreamTestStart>Duration+35){ Finish(false,TEXT("stream state timed out")); return; }
    const FString Stats=FString::Printf(TEXT("encoder=%s kbps=%d dropped=%d retry=%d seconds=%.2f"),
        *State.Encoder,State.Kbps,State.Dropped,State.Retry,State.Seconds);
    if(StreamTestStage==1&&State.State==EStudioLiveState::Live)
    {
        bStreamTestSawLive=true;
        FFileHelper::SaveStringToFile(Stats,*(FPaths::ProjectSavedDir()/TEXT("Studio-stream-live.txt")));
        StreamTestStage=2;
    }
    if(StreamTestStage==2&&State.State==EStudioLiveState::Live&&State.Kbps>0&&State.Seconds>=Duration&&
       (!Reconnect||State.Retry>0))
    {
        Live->Stop();
        StreamTestStage=3;
        FFileHelper::SaveStringToFile(Stats,*(FPaths::ProjectSavedDir()/TEXT("Studio-stream-stopped.txt")));
    }
    if(StreamTestStage==3&&State.State==EStudioLiveState::Idle)
    {
        FString Extra;
        FFileHelper::LoadFileToString(Extra,*(FPaths::ProjectSavedDir()/TEXT("Studio-stream-stopped.txt")));
        Finish(bStreamTestSawLive,Extra+(bStreamTestMixed?TEXT(" app_sources=2"):TEXT("")));
    }
}

namespace
{
void SaveTestUI(const TSharedRef<SWidget>& Widget,const TCHAR* Filename)
{
    TArray<FColor> Ui;
    FIntVector Extent;
    if(!FSlateApplication::Get().TakeScreenshot(Widget,Ui,Extent)||Ui.Num()!=Extent.X*Extent.Y) return;
    for(auto& Pixel:Ui) Pixel.A=255;
    TArray64<uint8> Png;
    FImageUtils::PNGCompressImageArray(Extent.X,Extent.Y,Ui,Png);
    FFileHelper::SaveArrayToFile(Png,*(FPaths::ProjectSavedDir()/Filename));
}

bool CreateFixtures(const FString& Folder)
{
    if(!IFileManager::Get().MakeDirectory(*Folder,true)) return false;
    constexpr int32 W=48,H=96;  // Portrait image, to exercise Fit letterboxing.
    TArray<FColor> Pixels;
    for(int32 Y=0;Y<H;++Y)
        for(int32 X=0;X<W;++X)
            Pixels.Add(Y<H/8?FColor(255,0,0,0):Y<H/2?FColor::Red:FColor::Blue);
    TArray64<uint8> Png;
    FImageUtils::PNGCompressImageArray(W,H,Pixels,Png);
    if(!FFileHelper::SaveArrayToFile(Png,*(Folder/TEXT("背景.png")))) return false;
    auto& Images=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    auto Jpg=Images.CreateImageWrapper(EImageFormat::JPEG);
    if(!Jpg->SetRaw(Pixels.GetData(),Pixels.Num()*sizeof(FColor),W,H,ERGBFormat::BGRA,8)) return false;
    if(!FFileHelper::SaveArrayToFile(Jpg->GetCompressed(98),*(Folder/TEXT("背景.jpg")))) return false;
    uint8* WebP=nullptr;
    const size_t Len=WebPEncodeLosslessBGRA(reinterpret_cast<const uint8*>(Pixels.GetData()),W,H,W*4,&WebP);
    const bool OK=Len&&FFileHelper::SaveArrayToFile(TArrayView<const uint8>(WebP,int32(Len)),*(Folder/TEXT("背景.webp")));
    WebPFree(WebP);
    for(auto& Color:Pixels) Color=FColor::Blue;
    Png.Reset();
    FImageUtils::PNGCompressImageArray(W,H,Pixels,Png);
    return OK&&FFileHelper::SaveArrayToFile(Png,*(Folder/TEXT("blue.png")))
        &&FFileHelper::SaveStringToFile(TEXT("not an image"),*(Folder/TEXT("bad.png")));
}
}

void AStudioMode::TestWorkspace()
{
    if(Busy()||!PendingPictures.IsEmpty()||TestTime<TestAfter) return;
    auto Check=[this](bool OK,const TCHAR* Name){
        bTestOK&=OK;
        TestDetails+=FString::Printf(TEXT("%s=%d\n"),Name,OK);
    };
    auto Advance=[this]{++TestStep; TestAfter=TestTime+.25;};
    auto Path=[this](const TCHAR* File){return TestFolder/File;};
    auto PreviewBounds=[this]{
        const auto Preview=TestLivePreview.Pin();
        return Preview?Preview->GetPaintSpaceGeometry().GetRenderBoundingRect():FSlateRect();
    };
    const auto DrawerBounds=[this]{
        const auto Drawer=TestLiveDrawer.Pin();
        return Drawer&&Drawer->GetVisibility()==EVisibility::Visible?
            Drawer->GetPaintSpaceGeometry().GetRenderBoundingRect():FSlateRect();
    };
    const auto ActivateButton=[](const TWeakPtr<SButton>& Weak){
        if(auto Button=Weak.Pin())
        {
            const FKeyEvent Enter(EKeys::Enter,FModifierKeysState(),0,false,0,0);
            const auto& Geometry=Button->GetCachedGeometry();
            Button->OnKeyDown(Geometry,Enter);
            Button->OnKeyUp(Geometry,Enter);
        }
    };
    auto Samples=[this](FColor& Top,FColor& Bottom,FColor& Edge){
        TArray<FColor> Pixels;
        if(!Screen->GameThread_GetRenderTargetResource()->ReadPixels(Pixels)||Pixels.Num()!=1920*1080) return false;
        Top=Pixels[1920*50+960]; Bottom=Pixels[1920*1000+65]; Edge=Pixels[1920*260+65];
        return true;
    };
    switch(TestStep)
    {
        case 0:
            TestFolder=FPaths::ProjectSavedDir()/TEXT("Studio-Smoke")/FGuid::NewGuid().ToString(EGuidFormats::Digits);
            WorkingPath=Path(TEXT("Studio.json"));
            Check(CreateFixtures(TestFolder),TEXT("fixtures"));
            ActiveTab=3;
            HandleDrop({Path(TEXT("背景.png"))});
            Advance();
            break;
        case 1:
        {
            FColor Top,Bottom,Edge;
            Check(Pictures.Contains(Path(TEXT("背景.png")).ToLower())&&Look.Layers.Num()==1&&Samples(Top,Bottom,Edge)
                &&Edge.R>220&&Edge.B<30&&Bottom.B>220&&Bottom.R<30,TEXT("png_fill_pixels"));
            if(auto* L=ActiveLayer()) L->Fit=EStudioFit::Fit;
            Advance();
            break;
        }
        case 2:
        {
            FColor Top,Bottom,Edge;
            Check(Samples(Top,Bottom,Edge)&&Top.G>220&&Top.R<30&&Edge.G>220&&Edge.R<30,TEXT("png_fit_alpha_pixels"));
            RequestPicture(Path(TEXT("背景.jpg")),SelectedLayer);
            if(auto* L=ActiveLayer()) L->Fit=EStudioFit::Fill;
            Advance();
            break;
        }
        case 3:
        {
            FColor Top,Bottom,Edge;
            Check(ActiveLayer()&&ActiveLayer()->Path==Path(TEXT("背景.jpg"))&&Samples(Top,Bottom,Edge)&&Edge.R>190&&Bottom.B>190,TEXT("jpg_pixels"));
            RequestPicture(Path(TEXT("背景.webp")),SelectedLayer);
            if(auto* L=ActiveLayer()) L->Fit=EStudioFit::Stretch;
            Advance();
            break;
        }
        case 4:
        {
            FColor Top,Bottom,Edge;
            Check(ActiveLayer()&&ActiveLayer()->Path==Path(TEXT("背景.webp"))&&Samples(Top,Bottom,Edge)&&Edge.R>220&&Bottom.B>220,TEXT("webp_pixels"));
            RequestPicture(Path(TEXT("bad.png")));
            Advance();
            break;
        }
        case 5:
        {
            FColor Top,Bottom,Edge;
            Check(Look.Layers.Num()==2&&PictureErrors.Contains(Path(TEXT("bad.png")).ToLower()),TEXT("bad_picture_preserved_lower_layers"));
            Check(Samples(Top,Bottom,Edge)&&Top.G>220&&Edge.R>220&&Bottom.B>220,TEXT("webp_stretch_alpha_pixels"));
            RemoveLayer(SelectedLayer);
            if(!Look.Layers.IsEmpty())
            {
                SelectLayer(Look.Layers[0].Id);
                Look.Layers[0].Center=FVector2D(.75,.5);
            }
            Advance();
            break;
        }
        case 6:
        {
            FColor Top,Bottom,Edge;
            Check(Samples(Top,Bottom,Edge)&&Edge.G>220&&Bottom.G>220,TEXT("image_offset_pixels"));
            ResetPreview();
            RequestPicture(Path(TEXT("blue.png")));
            EditLayer(SelectedLayer,[](auto& L){L.Center=FVector2D(.10,.275); L.Size=FVector2D(.2,.30); L.Fit=EStudioFit::Stretch; L.Crop=FVector4(.2,.15,.3,.05);});
            Advance();
            break;
        }
        case 7:
        {
            FColor Top,Bottom,Edge;
            Check(Samples(Top,Bottom,Edge)&&Edge.B>220&&Edge.R<40&&Bottom.B>220,TEXT("layer_overlay_pixels"));
            FStudioLayerQuad Quad;
            Check(ActiveLayer()&&StudioLayerQuad(*ActiveLayer(),FIntPoint(32,32),Quad)&&
                Quad.UVMin.Equals(FVector2D(.2,.15),.001)&&Quad.UVMax.Equals(FVector2D(.7,.95),.001),TEXT("crop_uv"));
            if(ActiveLayer()) MoveLayer(SelectedLayer,0);
            Advance();
            break;
        }
        case 8:
        {
            FColor Top,Bottom,Edge;
            Check(Samples(Top,Bottom,Edge)&&Edge.R>220&&Edge.B<40,TEXT("layer_order_pixels"));
            MoveLayer(SelectedLayer,1);
            EditLayer(SelectedLayer,[](auto& L){L.Opacity=.5;});
            Advance();
            break;
        }
        case 9:
        {
            FColor Top,Bottom,Edge;
            Check(Samples(Top,Bottom,Edge)&&Edge.R>100&&Edge.B>100&&Edge.G<45,TEXT("layer_opacity_pixels"));
            EditLayer(SelectedLayer,[](auto& L){L.bVisible=false;});
            Advance();
            break;
        }
        case 10:
        {
            FColor Top,Bottom,Edge;
            Check(Samples(Top,Bottom,Edge)&&Edge.R>220&&Edge.B<40,TEXT("layer_hidden_pixels"));
            EditLayer(SelectedLayer,[](auto& L){L.bVisible=true;});
            if(ActiveLayer()) EditLayer(SelectedLayer,[](auto& L){L.bLocked=true;});
            MoveLayer(SelectedLayer,0);
            Check(Look.Layers.Num()==2&&Look.Layers.Last().Id==SelectedLayer,TEXT("locked_layer_cannot_reorder"));
            RemoveLayer(SelectedLayer);
            Check(Look.Layers.Num()==2&&ActiveLayer(),TEXT("locked_layer_cannot_delete"));
            SaveTestUI(Panel.ToSharedRef(),TEXT("Studio-Layers-UI.png"));
            bAdjustBackground=false;
            // Exercise Slate replies without dispatching any mouse input to the desktop.
            const auto Preview=BuildPreview();
            const auto Geometry=FGeometry::MakeRoot(FVector2f(1920,1080),FSlateLayoutTransform());
            const FVector2f Point(960,540);
            const TSet<FKey> Buttons;
            const FPointerEvent Left(0,Point,Point,Buttons,EKeys::LeftMouseButton,0,FModifierKeysState());
            const FPointerEvent Right(0,Point,Point,Buttons,EKeys::RightMouseButton,0,FModifierKeysState());
            const FPointerEvent Wheel(0,Point,Point,Buttons,FKey(),1,FModifierKeysState());
            const auto Frame=Look.Frame;
            ApplyPreset(3);
            Check(bCameraLocked&&Look.Frame==Frame,TEXT("camera_locked_by_default"));
            Preview->OnMouseWheel(Geometry,Wheel);
            Check(!Preview->OnMouseButtonDown(Geometry,Left).GetMouseCaptor()&&
                !Preview->OnMouseButtonDown(Geometry,Right).GetMouseCaptor()&&Look.Frame==Frame,
                TEXT("camera_locked_blocks_drag_rotate_zoom"));
            bCameraLocked=false;
            Preview->OnMouseWheel(Geometry,Wheel);
            Check(Preview->OnMouseButtonDown(Geometry,Left).GetMouseCaptor()==Preview&&
                Preview->OnMouseButtonDown(Geometry,Right).GetMouseCaptor()==Preview&&Look.Frame.Zoom>Frame.Zoom,
                TEXT("camera_unlocked_accepts_drag_rotate_zoom"));
            Preview->OnMouseButtonDoubleClick(Geometry,Left);
            Check(Look.Frame==FStudioFraming(),TEXT("camera_unlocked_reset"));
            ApplyPreset(3);
            Check(Look.Frame!=Frame,TEXT("camera_unlocked_preset"));
            bCameraLocked=true;
            const auto FullBody=Look.Frame;
            Preview->OnMouseButtonDoubleClick(Geometry,Left);
            Check(Look.Frame==FullBody,TEXT("camera_locked_reset"));
            Look.Frame=Frame;
            ActiveTab=2;
            Look.LightColor=FLinearColor::FromSRGBColor(FColor(255,193,112));
            Check(SaveScene({},TEXT("直播场景")),TEXT("save_scene"));
            TestScene=Library.Selected;
            ApplyColor(FLinearColor::Blue);
            Check(IsDirty(),TEXT("working_dirty"));
            FStudioLibrary Copy=Library;
            Copy.Working=Look;
            FStudioLibrary Loaded;
            Check(Copy.Write(WorkingPath)&&Loaded.Read(WorkingPath)&&Loaded.Find(TestScene)&&Loaded.Working==Look
                &&Loaded.Find(TestScene)->Look.Layers.Num()==2,TEXT("preset_and_workspace_roundtrip"));
            FStudioLibraryV1 Old;
            Old.Working.Background=EStudioBackground::Picture;
            Old.Working.Picture.Path=Path(TEXT("背景.png"));
            Old.Working.Picture.Scale=.75;
            Old.Working.Picture.Offset=FVector2D(.17,-.2);
            FString OldJson,Backup;
            FStudioLibrary Converted,Reloaded;
            const FString V1=Path(TEXT("V1.json"));
            Check(FJsonObjectConverter::UStructToJsonObjectString(Old,OldJson)&&
                FFileHelper::SaveStringToFile(OldJson,*V1)&&Converted.Read(V1)&&Converted.bNeedsV1Backup&&
                Converted.Working.Layers.Num()==1&&Converted.Working.Layers[0].Center.Equals(FVector2D(.67,.3),.001)&&
                Converted.Working.Layers[0].Size.Equals(FVector2D(.75),.001)&&Converted.Write(V1)&&
                FFileHelper::LoadFileToString(Backup,*(V1+TEXT(".v1.bak")))&&Backup==OldJson&&
                Reloaded.Read(V1)&&!Reloaded.bNeedsV1Backup&&Reloaded.Working==Converted.Working&&
                Reloaded.Working.LightColor==FLinearColor::White,TEXT("v1_migration_and_backup"));
            Check(RenameScene(TestScene,TEXT("晚间直播")),TEXT("rename_scene"));
            auto Bad=Look;
            Bad.Model=Path(TEXT("missing.vrm"));
            TestBrokenModel=FGuid::NewGuid();
            Library.Scenes.Add(FStudioScene{TestBrokenModel,TEXT("坏模型"),Bad});
            Bad=Look;
            if(!Bad.Layers.IsEmpty()) Bad.Layers[0].Path=Path(TEXT("missing.webp"));
            TestBrokenPicture=FGuid::NewGuid();
            Library.Scenes.Add(FStudioScene{TestBrokenPicture,TEXT("坏图片"),Bad});
            SwitchScene(TestBrokenModel);
            Advance();
            break;
        }
        case 11:
            SaveTestUI(Panel.ToSharedRef(),TEXT("Studio-Camera-UI.png"));
            TestExpandedPreviewBounds=PreviewBounds();
            bInspector=false;
            Check(Library.Selected==TestScene&&Avatar&&Look.Color==FLinearColor::Blue&&
                SceneMessage.StartsWith(TEXT("未切换场景")),TEXT("bad_model_preserved"));
            SwitchScene(TestBrokenPicture);
            Advance();
            break;
        case 12:
            SaveTestUI(Panel.ToSharedRef(),TEXT("Studio-Folded-UI.png"));
            Check(TestExpandedPreviewBounds.GetSize2f().X>0&&TestExpandedPreviewBounds.GetSize2f().Y>0&&
                TestExpandedPreviewBounds==PreviewBounds(),TEXT("inspector_toggle_preserves_preview_bounds"));
            Check(!bLiveDock&&DrawerBounds().GetSize2f().Y==0,TEXT("live_drawer_starts_closed"));
            ActivateButton(TestOpenLiveDrawer);
            ActiveTab=3;
            bInspector=true;
            Check(Library.Selected==TestBrokenPicture&&Avatar&&PictureErrors.Contains(Path(TEXT("missing.webp")).ToLower())
                &&Look.Layers.Num()==2,TEXT("missing_picture_preserves_layout"));
            SwitchScene(TestScene);
            Advance();
            break;
        case 13:
            TestExpandedDrawerBounds=DrawerBounds();
            Check(bLiveDock&&TestExpandedDrawerBounds.GetSize2f().Y>0&&
                TestExpandedPreviewBounds==PreviewBounds(),TEXT("live_drawer_open_preserves_preview_bounds"));
            SaveTestUI(Panel.ToSharedRef(),TEXT("Studio-LiveDrawer-UI.png"));
            ResizeLiveDock(-46);
            Check(Library.Selected==TestScene&&Avatar&&Pictures.Num()==2&&Look.Layers.Num()==2
                &&!IsDirty()&&Tracker.Running()&&Output.IsValid(),TEXT("switch_scene_keeps_tracking_output"));
            SwitchScene({});
            Advance();
            break;
        case 14:
        {
            const auto Resized=DrawerBounds();
            const bool Stable=TestExpandedPreviewBounds==PreviewBounds();
            const bool ResizedAtBottom=Resized.GetSize2f().Y<TestExpandedDrawerBounds.GetSize2f().Y&&
                FMath::IsNearlyEqual(Resized.Bottom,TestExpandedDrawerBounds.Bottom,.5f);
            Check(ResizedAtBottom&&Stable,TEXT("live_drawer_resize_preserves_preview_bounds"));
            if(!ResizedAtBottom||!Stable)
                TestDetails+=FString::Printf(TEXT("drawer resize: height %.2f -> %.2f, bottom %.2f -> %.2f, preview stable=%d\n"),
                    TestExpandedDrawerBounds.GetSize2f().Y,Resized.GetSize2f().Y,TestExpandedDrawerBounds.Bottom,Resized.Bottom,Stable);
            ActivateButton(TestCloseLiveDrawer);
            Check(!Library.Selected.IsValid()&&Avatar&&Look.Layers.IsEmpty()&&Tracker.Running()&&Output.IsValid(),
                TEXT("new_scene_inherits_character"));
            Check(Look.LightColor==FLinearColor::FromSRGBColor(FColor(255,193,112)),TEXT("new_scene_inherits_light_color"));
            SwitchScene(TestScene);
            Advance();
            break;
        }
        case 15:
            Check(!bLiveDock&&DrawerBounds().GetSize2f().Y==0&&
                TestExpandedPreviewBounds==PreviewBounds(),TEXT("live_drawer_close_preserves_preview_bounds"));
            Check(RemoveScene(TestScene)&&!Library.Selected.IsValid()&&Avatar&&Pictures.Num()==2,TEXT("delete_keeps_working"));
            if(TestWindowToken.IsEmpty()) FinishSmoke();
            else { Advance(); TestDeadline=TestTime+5; }
            break;
        default: if(TestStep>=16) TestWindowWorkspace(); break;
    }
}

void AStudioMode::FinishSmoke()
{
    FFileHelper::SaveStringToFile(FString::Printf(TEXT("passed=%d\n"),bTestOK)+TestDetails,
        *(FPaths::ProjectSavedDir()/TEXT("Studio-workspace.txt")));
    FPlatformMisc::RequestExitWithStatus(false,bTestOK?0:1);
}

void AStudioMode::TestWindowWorkspace()
{
    auto Advance=[this]{++TestStep; TestAfter=TestTime+.20; TestDeadline=TestTime+4;};
    auto Check=[this](bool OK,const TCHAR* Name){
        bTestOK&=OK; TestDetails+=FString::Printf(TEXT("%s=%d\n"),Name,OK);
    };
    auto OnDeadline=[&](bool OK,const TCHAR* Name){
        if(!OK&&TestTime<TestDeadline) return false;
        Check(OK,Name); return true;
    };
    auto Read=[this](FColor& A,FColor& B){
        TArray<FColor> Pixels;
        if(!Screen->GameThread_GetRenderTargetResource()->ReadPixels(Pixels)||Pixels.Num()!=1920*1080) return false;
        A=Pixels[1920*216+500]; B=Pixels[1920*216+1450];
        return true;
    };
    // Read pixels at most five times per second; never read back in the sustained timing interval.
    auto Match=[&](TFunctionRef<bool(const FColor&,const FColor&)> Predicate){
        TestAfter=TestTime+.20;
        FColor A,B;
        return Read(A,B)&&Predicate(A,B);
    };
    const auto TwoSources=[&]{return SourceSizes.Contains(TestLayerA)&&SourceSizes.Contains(TestLayerB);};
    const auto CaptureCount=[this]{return Algo::CountIf(Look.Layers,[this](const auto& L){return L.IsLiveCapture()&&SourceSizes.Contains(L.Id);});};
    const auto HwndA=reinterpret_cast<HWND>(TestNativeA);
    const auto HwndB=reinterpret_cast<HWND>(TestNativeB);
    switch(TestStep)
    {
        case 16:
        {
            const FString Prefix=TEXT("VLC-Capture-")+TestWindowToken;
            const auto Choices=FStudioWindowCapture::Choices();
            TArray<const FStudioWindowChoice*> Fixtures;
            for(const TCHAR* Suffix:{TEXT("-A"),TEXT("-B"),TEXT("-C"),TEXT("-D"),TEXT("-E")})
                if(const auto* Choice=Choices.FindByPredicate([&](const auto& C){return C.Title==Prefix+Suffix;})) Fixtures.Add(Choice);
            const bool bFound=Fixtures.Num()==FStudioLibrary::MaxLiveCaptures;
            if(!OnDeadline(bFound,TEXT("five_fixture_windows_enumerated"))) break;
            if(!bFound) { FinishSmoke(); return; }
            const auto* A=Fixtures[0];
            const auto* B=Fixtures[1];
            Look.Layers.Reset();
            Look.Color=FLinearColor::Green;
            RequestPicture(TestFolder/TEXT("背景.png"));
            EditLayer(SelectedLayer,[](auto& L){L.Center=FVector2D(.5,.8); L.Size=FVector2D(.3,.2);});
            RequestPicture(TestFolder/TEXT("背景.jpg"));
            EditLayer(SelectedLayer,[](auto& L){L.Center=FVector2D(.2,.8); L.Size=FVector2D(.3,.2);});
            RequestPicture(TestFolder/TEXT("背景.webp"));
            EditLayer(SelectedLayer,[](auto& L){L.Center=FVector2D(.8,.8); L.Size=FVector2D(.3,.2);});
            if(!BindWindow(*A))
            { Check(false,TEXT("wgc_bind_a")); TestDetails+=BackgroundMessage+TEXT("\n"); FinishSmoke(); return; }
            TestNativeA=A->Handle; TestLayerA=SelectedLayer;
            EditLayer(TestLayerA,[](auto& L){L.Fit=EStudioFit::Stretch; L.Center=FVector2D(.25,.2); L.Size=FVector2D(.48,.36);});
            if(!BindWindow(*B))
            { Check(false,TEXT("wgc_bind_b")); TestDetails+=BackgroundMessage+TEXT("\n"); FinishSmoke(); return; }
            TestNativeB=B->Handle; TestLayerB=SelectedLayer;
            EditLayer(TestLayerB,[](auto& L){L.Fit=EStudioFit::Stretch; L.Center=FVector2D(.75,.2); L.Size=FVector2D(.48,.36);});
            for(int32 I=2;I<Fixtures.Num();++I)
            {
                if(!BindWindow(*Fixtures[I]))
                { Check(false,TEXT("wgc_bind_extra")); TestDetails+=BackgroundMessage+TEXT("\n"); FinishSmoke(); return; }
                EditLayer(SelectedLayer,[I](auto& L){L.Center=FVector2D(.22+.25*(I-2),.53); L.Size=FVector2D(.2,.18);});
            }
            Check(!BindWindow(*A)&&BackgroundMessage.Contains(TEXT("5")),TEXT("five_window_limit"));
            Check(SaveScene({},TEXT("窗口画布")),TEXT("window_scene_saved"));
            TestWindowsScene=Library.Selected;
            FStudioLibrary Reloaded;
            Check(Reloaded.Read(WorkingPath)&&Reloaded.Working.Layers.Num()==FStudioLibrary::MaxLayers,
                TEXT("five_window_scene_round_trip"));
            Advance();
            break;
        }
        case 17:
            if(!OnDeadline(CaptureCount()==FStudioLibrary::MaxLiveCaptures&&Match([](const auto& A,const auto& B){
                return A.R>220&&A.G<30&&A.B<30&&B.B>220&&B.R<30;
            }),TEXT("five_wgc_sources_and_composite_pixels"))) break;
            if(!TwoSources())
                TestDetails+=FString::Printf(TEXT("wgc_status: %s / %s\n"),*WindowStatus.FindRef(TestLayerA),*WindowStatus.FindRef(TestLayerB));
            if(TestStressSeconds)
            {
                TestStressStart=FPlatformTime::Seconds();
                TestStressNextSample=TestStressStart+5;
            }
            Advance();
            break;
        case 18:
        {
            if(!TestStressSeconds) SaveTestUI(Panel.ToSharedRef(),TEXT("Studio-Windows-UI.png"));
            if(TestStressSeconds)
            {
                ++TestStressFrames;
                const double Now=FPlatformTime::Seconds();
                if(Now<TestStressStart+TestStressSeconds)
                {
                    if(Now>=TestStressNextSample)
                    {
                        const double Actual=5+Now-TestStressNextSample;
                        const double Rate=TestStressFrames/Actual;
                        const auto Memory=FPlatformMemory::GetStats().UsedPhysical;
                        ++TestStressSamples;
                        if(CaptureCount()!=FStudioLibrary::MaxLiveCaptures) ++TestStressMisses;
                        if(!TestStressBaseMemory&&Now>=TestStressStart+10) TestStressBaseMemory=Memory;
                        if(TestStressBaseMemory)
                        {
                            TestStressMinFPS=FMath::Min(TestStressMinFPS,Rate);
                            TestStressPeakMemory=FMath::Max(TestStressPeakMemory,Memory);
                        }
                        TestStressNextSample=Now+5;
                        TestStressFrames=0;
                    }
                    break;
                }
                const double Growth=TestStressBaseMemory&&TestStressPeakMemory>TestStressBaseMemory?
                    (TestStressPeakMemory-TestStressBaseMemory)/1048576.0:0;
                TestDetails+=FString::Printf(TEXT("stress_seconds=%.1f windows=%dx%d+%dx%d samples=%d min_fps=%.1f working_set_growth_mb=%.1f\n"),
                    Now-TestStressStart,SourceSizes.FindRef(TestLayerA).X,SourceSizes.FindRef(TestLayerA).Y,
                    SourceSizes.FindRef(TestLayerB).X,SourceSizes.FindRef(TestLayerB).Y,TestStressSamples,TestStressMinFPS,Growth);
                Check(TestStressBaseMemory&&TestStressMisses==0&&TestStressMinFPS>=30&&Growth<=128,TEXT("sustained_capture"));
            }
            // Cover A with B, then change A behind B; its independently captured pixels must still update.
            RECT Cover{};
            if(::GetWindowRect(HwndB,&Cover))
                ::SetWindowPos(HwndA,HwndB,Cover.left,Cover.top,0,0,SWP_NOACTIVATE|SWP_NOSIZE);
            ::PostMessageW(HwndA,WM_APP+1,0,0);
            Advance();
            break;
        }
        case 19:
            if(!OnDeadline(Match([](const auto& A,const auto& B){
                return A.R>220&&A.G>220&&A.B<30&&B.B>220;
            }),TEXT("wgc_updates_when_occluded"))) break;
            TestOldWindowSize=SourceSizes.FindRef(TestLayerA);
            ::SetWindowPos(HwndA,nullptr,0,0,640,480,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOMOVE);
            Advance();
            break;
        case 20:
            if(!OnDeadline(TwoSources()&&SourceSizes.FindRef(TestLayerA)!=TestOldWindowSize,TEXT("wgc_window_resize"))) break;
            ::ShowWindowAsync(HwndA,SW_MINIMIZE);
            Advance();
            break;
        case 21:
            if(!OnDeadline(!SourceSizes.Contains(TestLayerA)&&Match([](const auto& A,const auto& B){
                return A.G>220&&A.R<30&&A.B<30&&B.B>220;
            }),TEXT("wgc_minimize_reveals_bottom"))) break;
            ::ShowWindowAsync(HwndA,SW_RESTORE);
            Advance();
            break;
        case 22:
            if(!OnDeadline(TwoSources(),TEXT("wgc_resume_restored_window"))) break;
            SwitchScene({});
            Advance();
            break;
        case 23:
            Check(!Library.Selected.IsValid()&&SourceSizes.IsEmpty()&&Avatar,TEXT("wgc_stopped_on_other_scene"));
            SwitchScene(TestWindowsScene);
            Advance();
            break;
        case 24:
            if(!OnDeadline(TwoSources()&&Library.Selected==TestWindowsScene,TEXT("wgc_retains_authorized_window_same_run"))) break;
            ::PostMessageW(HwndA,WM_CLOSE,0,0);
            Advance();
            break;
        case 25:
            if(!OnDeadline(!SourceSizes.Contains(TestLayerA)&&SourceSizes.Contains(TestLayerB)&&Look.Layers.Num()==FStudioLibrary::MaxLayers,
                TEXT("wgc_window_close_retains_layout"))) break;
            WindowCapture.Reset(); // Simulate a new process with the saved scene but no live authorizations.
            WindowStatus.Reset();
            Advance();
            break;
        case 26:
            Check(CaptureCount()==0&&Look.Layers.Num()==FStudioLibrary::MaxLayers,
                TEXT("wgc_saved_handles_not_restored"));
            Advance();
            break;
        case 27:
        {
            if(!bTestDisplayCapture) { FinishSmoke(); break; }
            const auto Displays=FStudioWindowCapture::Displays();
            Look.Layers.Reset();
            if(Displays.IsEmpty()||!BindWindow(Displays[0]))
            { Check(false,TEXT("wgc_display_bound")); TestDetails+=BackgroundMessage+TEXT("\n"); FinishSmoke(); break; }
            TestDisplayLayer=SelectedLayer;
            // Receive a real frame, but never composite, read back or save desktop pixels.
            EditLayer(TestDisplayLayer,[](auto& L){L.Opacity=0;});
            Advance();
            break;
        }
        case 28:
        {
            auto* L=FindLayer(TestDisplayLayer);
            if(!OnDeadline(L&&L->Type==EStudioLayerType::Display&&SourceSizes.Contains(TestDisplayLayer),TEXT("wgc_display_frame"))) break;
            TestDetails+=FString::Printf(TEXT("display_status: %s\n"),*WindowStatus.FindRef(TestDisplayLayer));
            if(L)
            {
                L->bVisible=false;
                FStudioLibrary Reloaded;
                SaveWorkspace();
                Check(Reloaded.Read(WorkingPath)&&Reloaded.Working.Layers.Num()==1&&
                    Reloaded.Working.Layers[0].Type==EStudioLayerType::Display,TEXT("display_scene_round_trip"));
            }
            FinishSmoke();
            break;
        }
        default: break;
    }
}
