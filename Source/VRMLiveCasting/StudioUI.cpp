#include "StudioMode.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SWindow.h"
#include "Widgets/SBoxPanel.h"
#include "Styling/CoreStyle.h"
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include "Windows/HideWindowsPlatformTypes.h"

// The raw scene capture has no coverage channel. Always draw it as opaque.
class SStudioImage : public SImage
{
public:
    virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,
        FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool) const override
    {
        FSlateDrawElement::MakeBox(Out,Layer,G.ToPaintGeometry(),GetImageAttribute().Get(),ESlateDrawEffect::NoBlending);
        return Layer;
    }
};

static HWND OwnerWindow()
{
    auto Window=FSlateApplication::Get().GetActiveTopLevelWindow();
    return Window&&Window->GetNativeWindow()?(HWND)Window->GetNativeWindow()->GetOSWindowHandle():nullptr;
}

void AStudioMode::SelectFile(bool Video)
{
    WCHAR File[8192]={};
    OPENFILENAMEW Dialog={};
    Dialog.lStructSize=sizeof(Dialog);
    Dialog.hwndOwner=OwnerWindow();
    Dialog.lpstrFile=File;
    Dialog.nMaxFile=UE_ARRAY_COUNT(File);
    Dialog.lpstrFilter=Video?L"Video\0*.mp4;*.avi;*.mov;*.mkv\0":L"VRM Avatar\0*.vrm\0";
    Dialog.Flags=OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
    if(GetOpenFileNameW(&Dialog))
    {
        if(Video) Tracker.Start(File,0);
        else LoadAvatar(File);
    }
}

void AStudioMode::CustomColor()
{
    static COLORREF Palette[16]={};
    CHOOSECOLORW Dialog={};
    Dialog.lStructSize=sizeof(Dialog);
    Dialog.hwndOwner=OwnerWindow();
    Dialog.lpCustColors=Palette;
    Dialog.Flags=CC_RGBINIT|CC_FULLOPEN;
    FColor C=Opt.Color.ToFColorSRGB();
    Dialog.rgbResult=RGB(C.R,C.G,C.B);
    if(ChooseColorW(&Dialog))
        Opt.Color=FLinearColor::FromSRGBColor(FColor(GetRValue(Dialog.rgbResult),GetGValue(Dialog.rgbResult),GetBValue(Dialog.rgbResult)));
}

void AStudioMode::ToggleOutput()
{
    if(auto Existing=Output.Pin()){ Existing->RequestDestroyWindow(); return; }
    auto Window=SNew(SWindow).Title(FText::FromString(TEXT("VRMLiveCasting - OBS")))
        .ClientSize(FVector2D(1920,1080)).IsTopmostWindow(false)
        .SizingRule(ESizingRule::UserSized).ShouldPreserveAspectRatio(true)
        [ SNew(SStudioImage).Image(&Image) ];
    Output=Window;
    FSlateApplication::Get().AddWindow(Window);
}

TSharedRef<SWidget> AStudioMode::BuildUI()
{
    const FLinearColor Canvas=FLinearColor::FromSRGBColor(FColor(15,18,25));
    const FLinearColor Surface=FLinearColor::FromSRGBColor(FColor(27,32,43));
    const FLinearColor Mint=FLinearColor::FromSRGBColor(FColor(103,231,207));
    const FLinearColor Muted=FLinearColor::FromSRGBColor(FColor(169,183,204));
    auto Label=[](TAttribute<FText> Text,int FontSize,FLinearColor Tint){
        return SNew(STextBlock).Text(Text).Font(FCoreStyle::GetDefaultFontStyle("Regular",FontSize))
            .ColorAndOpacity(Tint);
    };
    auto Button=[&](FString Title,TFunction<void()> Action,bool Primary=false){
        return SNew(SButton).ContentPadding(FMargin(11,7)).HAlign(HAlign_Center)
            .ButtonColorAndOpacity(Primary?Mint:FLinearColor(.072,.094,.14))
            .OnClicked_Lambda([Action]{Action();return FReply::Handled();})
            [ Label(FText::FromString(Title),11,Primary?Mint:FLinearColor::White) ];
    };
    auto Box=SNew(SVerticalBox);
    auto Row=[&](TSharedRef<SWidget> W){Box->AddSlot().AutoHeight().Padding(0,3)[W];};
    auto Section=[&](const TCHAR* Text){
        Box->AddSlot().AutoHeight().Padding(0,15,0,5)[Label(FText::FromString(Text),11,Mint)];
    };
    auto Slider=[&](const TCHAR* Title,float& Field,float Low,float High){
        float* Ptr=&Field;
        Row(SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(78)[Label(FText::FromString(Title),10,Muted)]]
            +SHorizontalBox::Slot().VAlign(VAlign_Center)[SNew(SSlider).SliderHandleColor(Mint)
                .Value_Lambda([=]{return (*Ptr-Low)/(High-Low);})
                .OnValueChanged_Lambda([=](float Value){*Ptr=FMath::Lerp(Low,High,Value);})]
            +SHorizontalBox::Slot().AutoWidth().Padding(8,0,0,0)[SNew(SBox).WidthOverride(44)
                [SNew(STextBlock).Text_Lambda([Ptr]{return FText::FromString(FString::Printf(TEXT("%.2f"),*Ptr));})]]);
    };
    Row(Label(FText::FromString(TEXT("VRM  /  LIVE")),17,FLinearColor::White));
    Section(TEXT("01    角色"));
    Row(Button(TEXT("选择 VRM 模型"),[this]{SelectFile(false);},true));
    Row(SNew(STextBlock).ColorAndOpacity(Muted).AutoWrapText(true).Text_Lambda([this]{
        return FText::FromString(Message.IsEmpty()?(Opt.File.IsEmpty()?TEXT("请加载本地模型"):FPaths::GetCleanFilename(Opt.File)):Message);}));
    Section(TEXT("02    动作捕捉"));
    Row(SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth()[Button(TEXT("−"),[this]{Opt.Camera=FMath::Max(0,Opt.Camera-1);})]
        +SHorizontalBox::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
            [SNew(STextBlock).Text_Lambda([this]{return FText::FromString(FString::Printf(TEXT("摄像头   %d"),Opt.Camera));})]
        +SHorizontalBox::Slot().AutoWidth()[Button(TEXT("+"),[this]{Opt.Camera=FMath::Min(31,Opt.Camera+1);})]);
    Row(SNew(SHorizontalBox)
        +SHorizontalBox::Slot()[Button(TEXT("启动摄像头"),[this]{Tracker.Start(TEXT(""),Opt.Camera);})]
        +SHorizontalBox::Slot().AutoWidth().Padding(5,0,0,0)[Button(TEXT("停止"),[this]{Tracker.Stop();})]);
    Row(SNew(SHorizontalBox)
        +SHorizontalBox::Slot()[Button(TEXT("视频回放"),[this]{SelectFile(true);})]
        +SHorizontalBox::Slot().Padding(5,0,0,0)[Button(TEXT("模拟动作"),[this]{Tracker.Start(TEXT("demo"),0);})]);

    Row(SNew(SButton).HAlign(HAlign_Center).ButtonColorAndOpacity(FLinearColor(.072,.094,.14))
        .OnClicked_Lambda([this]{Opt.Mirror=!Opt.Mirror;return FReply::Handled();})
        [SNew(STextBlock).Text_Lambda([this]{return FText::FromString(Opt.Mirror?TEXT("镜像  ·  开"):TEXT("镜像  ·  关"));})]);
    Slider(TEXT("灵敏度"),Opt.Gain,.25,2);
    Slider(TEXT("防抖"),Opt.Smooth,0,1);
    Slider(TEXT("眨眼阈值"),Opt.Blink,0,.6);
    Slider(TEXT("嘴型幅度"),Opt.Mouth,.25,3);
    Section(TEXT("03    表情快捷键"));
    Row(Label(FText::FromString(TEXT("F1 自动    F2 开心    F3 生气\nF4 难过    F5 惊讶    F6 校准")),10,Muted));
    Section(TEXT("04    画面"));
    Slider(TEXT("镜头缩放"),Opt.Zoom,.55,1.85);
    Slider(TEXT("镜头高度"),Opt.Height,-.3,.25);
    Slider(TEXT("灯光强度"),Opt.Light,0,8);
    Row(SNew(SHorizontalBox)
        +SHorizontalBox::Slot()[Button(TEXT("绿幕"),[this]{Opt.Color=FLinearColor::Green;})]
        +SHorizontalBox::Slot().Padding(4,0)[Button(TEXT("蓝幕"),[this]{Opt.Color=FLinearColor::Blue;})]
        +SHorizontalBox::Slot()[Button(TEXT("自定义"),[this]{CustomColor();})]);
    auto White=FCoreStyle::Get().GetBrush("WhiteBrush");
    return SNew(SBorder).BorderImage(White).BorderBackgroundColor(Canvas).Padding(0)
    [
        SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth()
        [ SNew(SBox).WidthOverride(310)
            [ SNew(SBorder).BorderImage(White).BorderBackgroundColor(Surface).Padding(20)
                [ SNew(SScrollBox)+SScrollBox::Slot()[Box] ] ] ]
        +SHorizontalBox::Slot().Padding(24)
        [ SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight()[Label(FText::FromString(TEXT("预览     /     1920 × 1080")),12,Muted)]
            +SVerticalBox::Slot().Padding(0,20)
                [SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[SNew(SStudioImage).Image(&Image)]]
            +SVerticalBox::Slot().AutoHeight()
            [ SNew(SHorizontalBox)
                +SHorizontalBox::Slot().VAlign(VAlign_Center)[SNew(STextBlock).ColorAndOpacity(Mint).AutoWrapText(true)
                    .Text_Lambda([this]{return FText::FromString(FString::Printf(TEXT("%s    /    %.0f FPS"),*Tracker.Status,FPS));})]
                +SHorizontalBox::Slot().AutoWidth().Padding(6,0)[Button(TEXT("重新校准"),[this]{Tracker.Calibrate();})]
                +SHorizontalBox::Slot().AutoWidth()[Button(TEXT("开关 OBS 窗口"),[this]{ToggleOutput();},true)]
            ]
        ]
    ];
}
