#include "StudioMode.h"
#include "StudioWindowCapture.h"
#include "StudioLive.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/DragAndDrop.h"
#include "Rendering/DrawElements.h"
#include "Misc/DefaultValueHelper.h"
#include "Misc/MessageDialog.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
FText T(const TCHAR* Value){ return FText::FromString(Value); }
FLinearColor C(uint8 R,uint8 G,uint8 B){ return FLinearColor::FromSRGBColor(FColor(R,G,B)); }
const FLinearColor Ink=C(237,243,250), Muted=C(155,175,194), Mint=C(108,232,200),
    Danger=C(255,147,140), Warn=C(255,205,131), Dark=C(8,28,30);
const FSlateRoundedBoxBrush Canvas(C(13,17,24),0),
    Chrome(C(20,27,37),0), Card(C(24,33,45),12), PreviewWell(C(6,11,17),8);

TSharedRef<STextBlock> Label(TAttribute<FText> Text,int32 Size=11,TAttribute<FSlateColor> Color=FSlateColor(Ink),bool Bold=false)
{
    return SNew(STextBlock).Text(Text).ColorAndOpacity(Color)
        .Clipping(EWidgetClipping::OnDemand)
        .Font(FCoreStyle::GetDefaultFontStyle(Bold?"Bold":"Regular",Size+2));
}

const FButtonStyle& ButtonStyle(bool Primary)
{
    static const auto Make=[](FLinearColor Base,FLinearColor Hover,FLinearColor Down){
        return FButtonStyle()
            .SetNormal(FSlateRoundedBoxBrush(Base,7))
            .SetHovered(FSlateRoundedBoxBrush(Hover,7))
            .SetPressed(FSlateRoundedBoxBrush(Down,7))
            .SetDisabled(FSlateRoundedBoxBrush(C(36,43,53),7))
            .SetNormalPadding(FMargin(0))
            .SetPressedPadding(FMargin(0));
    };
    static const auto Standard=Make(C(38,50,65),C(52,71,86),C(31,45,57));
    static const auto Accent=Make(Mint,C(154,246,221),C(75,195,169));
    return Primary?Accent:Standard;
}

TSharedRef<SButton> Button(TAttribute<FText> Text,TFunction<void()> Action,bool Primary=false,
                           TAttribute<bool> Enabled=true,TAttribute<bool> Active=false)
{
    return SNew(SButton).ButtonStyle(&ButtonStyle(Primary))
        .IsEnabled(Enabled).ContentPadding(FMargin(8,9)).HAlign(HAlign_Center).VAlign(VAlign_Center)
        .OnClicked_Lambda([Action]{Action();return FReply::Handled();})
        [Label(Text,11,TAttribute<FSlateColor>::CreateLambda([Primary,Active]{
            return FSlateColor(Primary?Dark:Active.Get()?Mint:Ink);
        }),Primary)];
}

// Small vector icons keep the controls legible without depending on a system icon font.
enum class EStudioIcon { Eye, Lock, Delete, Grip };
class SStudioIcon : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SStudioIcon) : _Active(false) {}
        SLATE_ARGUMENT(EStudioIcon, Kind)
        SLATE_ATTRIBUTE(bool, Active)
    SLATE_END_ARGS()
    void Construct(const FArguments& Args){ Kind=Args._Kind; Active=Args._Active; }
    virtual FVector2D ComputeDesiredSize(float) const override
    { return Kind==EStudioIcon::Grip?FVector2D(12,22):FVector2D(22); }
    virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,
        FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool Enabled) const override
    {
        const bool On=Active.Get();
        auto Stroke=[&](TArray<FVector2f> Points,FLinearColor Color,float Width=1.8f){
            FSlateDrawElement::MakeLines(Out,Layer,G.ToPaintGeometry(),Points,
                ESlateDrawEffect::None,Enabled?Color:Muted*.35f,true,Width);
        };
        switch(Kind)
        {
        case EStudioIcon::Eye:
            Stroke({{1,11},{5,7},{8,5.5f},{11,5},{14,5.5f},{17,7},{21,11},
                    {17,15},{14,16.5f},{11,17},{8,16.5f},{5,15},{1,11}},On?Mint:Muted);
            if(On) Stroke({{11,8.5f},{13,10},{13,12},{11,13.5f},{9,12},{9,10},{11,8.5f}},Mint,2.5f);
            else Stroke({{3,3},{19,19}},Muted,2.3f);
            break;
        case EStudioIcon::Lock:
            Stroke({{4,10},{18,10},{18,19},{4,19},{4,10}},On?Warn:Muted);
            if(On) Stroke({{7,10},{7,6},{8,4},{10,3},{12,3},{14,4},{15,6},{15,10}},Warn);
            else Stroke({{7,10},{7,6},{8,4},{10,2},{13,2},{15,3},{16,5}},Muted);
            if(On) Stroke({{11,13},{11,16}},Warn,2.5f);
            break;
        case EStudioIcon::Delete:
            Stroke({{3,6},{19,6}},Danger);
            Stroke({{8,5},{9,3},{13,3},{14,5}},Danger);
            Stroke({{5,7},{6,19},{16,19},{17,7}},Danger);
            Stroke({{9,9},{9,16}},Danger);
            Stroke({{13,9},{13,16}},Danger);
            break;
        case EStudioIcon::Grip:
            for(float Y:{5.f,11.f,17.f})
            {
                Stroke({{2,Y},{4,Y}},On?Muted:Muted*.4f,2.4f);
                Stroke({{8,Y},{10,Y}},On?Muted:Muted*.4f,2.4f);
            }
            break;
        }
        return Layer;
    }
private:
    EStudioIcon Kind;
    TAttribute<bool> Active;
};

TSharedRef<SButton> IconButton(EStudioIcon Kind,TAttribute<bool> Active,TAttribute<FText> Hint,
                               TFunction<void()> Action,TAttribute<bool> Enabled=true)
{
    return SNew(SButton).ButtonStyle(&ButtonStyle(false)).ContentPadding(FMargin(6,7))
        .VAlign(VAlign_Center).HAlign(HAlign_Center).ToolTipText(Hint).IsEnabled(Enabled)
        .OnClicked_Lambda([Action]{Action();return FReply::Handled();})
        [SNew(SStudioIcon).Kind(Kind).Active(Active)];
}

HWND OwnerWindow()
{
    auto Window=FSlateApplication::Get().GetActiveTopLevelWindow();
    return Window&&Window->GetNativeWindow()?(HWND)Window->GetNativeWindow()->GetOSWindowHandle():nullptr;
}

const FKey ExpressionKeys[]={EKeys::F1,EKeys::F2,EKeys::F3,EKeys::F4,EKeys::F5};
const FName Expressions[]={NAME_None,"happy","angry","sad","surprised"};
const TCHAR* ExpressionLabels[]={TEXT("自动"),TEXT("开心"),TEXT("生气"),TEXT("难过"),TEXT("惊讶")};
const TCHAR* FitLabel(EStudioFit Fit)
{
    switch(Fit){case EStudioFit::Fit:return TEXT("等比适应");case EStudioFit::Stretch:return TEXT("拉伸");default:return TEXT("等比铺满");}
}

// The capture has no coverage channel. Keep the same opaque draw in preview and OBS.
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
}

class SStudioRoot : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SStudioRoot) {}
        SLATE_ARGUMENT(AStudioMode*, Studio)
        SLATE_DEFAULT_SLOT(FArguments, Content)
    SLATE_END_ARGS()
    void Construct(const FArguments& Args){ Studio=Args._Studio; ChildSlot[Args._Content.Widget]; }
    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnPreviewKeyDown(const FGeometry&,const FKeyEvent& E) override
    { return Studio->HandleHotkey(E); }
    virtual void OnDragEnter(const FGeometry&,const FDragDropEvent& E) override
    {
        if(auto Op=E.GetOperationAs<FExternalDragOperation>()) Studio->bDropActive=Op->HasFiles();
    }
    virtual void OnDragLeave(const FDragDropEvent&) override { Studio->bDropActive=false; }
    virtual FReply OnDragOver(const FGeometry&,const FDragDropEvent& E) override
    {
        const auto Op=E.GetOperationAs<FExternalDragOperation>();
        return Op&&Op->HasFiles()?FReply::Handled():FReply::Unhandled();
    }
    virtual FReply OnDrop(const FGeometry&,const FDragDropEvent& E) override
    {
        Studio->bDropActive=false;
        auto Drop=E.GetOperationAs<FExternalDragOperation>();
        if(!Drop||!Drop->HasFiles()) return FReply::Unhandled();
        Studio->HandleDrop(Drop->GetFiles());
        return FReply::Handled();
    }
private:
    AStudioMode* Studio=nullptr;
};

class SStudioPreview : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SStudioPreview) {}
        SLATE_ARGUMENT(AStudioMode*, Studio)
    SLATE_END_ARGS()
    virtual bool SupportsKeyboardFocus() const override { return true; }
    void Construct(const FArguments& Args)
    {
        Studio=Args._Studio;
        ChildSlot
        [
            SNew(SOverlay)
            +SOverlay::Slot()[SNew(SStudioImage).Image(&Studio->Image)]
            +SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
            [
                SNew(SBorder).BorderImage(&Card).Padding(FMargin(25,20))
                .Visibility_Lambda([this]{
                    return !Studio->Avatar&&!Studio->Busy()&&!Studio->bAdjustBackground?EVisibility::Visible:EVisibility::Collapsed;
                })
                [
                    SNew(SVerticalBox)
                    +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Label(T(TEXT("导入角色")),14,FSlateColor(Ink),true)]
                    +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0,8,0,12)
                    [Label(T(TEXT("拖入 .vrm 文件")),11,FSlateColor(Muted))]
                    +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [Button(T(TEXT("选择 VRM")), [this]{Studio->SelectFile(AStudioMode::EFile::Avatar);},true)]
                ]
            ]
            +SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(10)
            [
                SNew(SBorder).BorderImage(&Card).Padding(FMargin(12,7))
                .Visibility_Lambda([this]{
                    return Studio->bDropActive||Studio->bAdjustBackground||Studio->Busy()?EVisibility::HitTestInvisible:EVisibility::Collapsed;
                })
                [Label(TAttribute<FText>::CreateLambda([this]{
                    if(Studio->bDropActive) return T(TEXT("松开导入"));
                    if(Studio->bSceneLoading) return T(TEXT("正在切换场景…"));
                    if(Studio->bModelLoading) return T(TEXT("正在加载角色…"));
                    return T(TEXT("拖动图层 · 拖角或滚轮缩放"));
                }),11,FSlateColor(Mint))]
            ]
        ];
    }

    virtual int32 OnPaint(const FPaintArgs& Args,const FGeometry& G,const FSlateRect& Cull,
        FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool Enabled) const override
    {
        Layer=SCompoundWidget::OnPaint(Args,G,Cull,Out,Layer,Style,Enabled);
        const auto* L=Studio->ActiveLayer();
        if(!Studio->bAdjustBackground||!L||!L->bVisible) return Layer;
        FStudioLayerQuad Q;
        if(!LayerQuad(*L,Q)) return Layer;
        const FVector2D Size=G.GetLocalSize();
        const FVector2f A(Q.Min*Size),B(Q.Max*Size);
        FSlateDrawElement::MakeLines(Out,++Layer,G.ToPaintGeometry(),
            TArray<FVector2f>{A,{B.X,A.Y},B,{A.X,B.Y},A},ESlateDrawEffect::None,L->bLocked?Muted:Mint,true,1.5f);
        if(!L->bLocked)
            for(const FVector2f P:{A,FVector2f(B.X,A.Y),B,FVector2f(A.X,B.Y)})
                FSlateDrawElement::MakeBox(Out,Layer+1,G.ToPaintGeometry(FVector2f(7),FSlateLayoutTransform(P-FVector2f(3.5f))),
                    FCoreStyle::Get().GetBrush("WhiteBrush"),ESlateDrawEffect::None,Mint);
        if(bSnapX)
            FSlateDrawElement::MakeLines(Out,Layer+1,G.ToPaintGeometry(),TArray<FVector2f>{{float(Guide.X*Size.X),0},{float(Guide.X*Size.X),float(Size.Y)}},
                ESlateDrawEffect::None,Mint);
        if(bSnapY)
            FSlateDrawElement::MakeLines(Out,Layer+1,G.ToPaintGeometry(),TArray<FVector2f>{{0,float(Guide.Y*Size.Y)},{float(Size.X),float(Guide.Y*Size.Y)}},
                ESlateDrawEffect::None,Mint);
        return Layer+1;
    }

    virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override
    {
        const FKey Key=E.GetEffectingButton();
        if(Studio->Busy()||(!Studio->bAdjustBackground&&!Studio->CanEditCamera())
           ||(Key!=EKeys::LeftMouseButton&&(Key!=EKeys::RightMouseButton||Studio->bAdjustBackground))) return FReply::Unhandled();
        if(Studio->bAdjustBackground)
        {
            const FVector2D P=G.AbsoluteToLocal(E.GetScreenSpacePosition())/G.GetLocalSize();
            FStudioLayerQuad Q;
            const auto* Selected=Studio->ActiveLayer();
            Corner=FVector2D::ZeroVector;
            if(Selected&&Selected->bVisible&&!Selected->bLocked&&LayerQuad(*Selected,Q))
                for(double X : {-1.,1.}) for(double Y : {-1.,1.})
                {
                    const FVector2D C(X<0?Q.Min.X:Q.Max.X,Y<0?Q.Min.Y:Q.Max.Y);
                    if(((P-C)*G.GetLocalSize()).Size()<10) Corner=FVector2D(X,Y);
                }
            if(Corner.IsZero())
            {
                Studio->SelectedLayer.Invalidate();
                for(int32 I=Studio->Look.Layers.Num()-1;I>=0;--I)
                {
                    const auto& L=Studio->Look.Layers[I];
                    if(L.bVisible&&LayerQuad(L,Q)&&P.X>=Q.Min.X&&P.X<=Q.Max.X&&P.Y>=Q.Min.Y&&P.Y<=Q.Max.Y)
                    { Studio->SelectedLayer=L.Id; break; }
                }
            }
            if(auto* L=Studio->ActiveLayer();L&&!L->bLocked)
            { StartCenter=L->Center; StartSize=L->Size; StartPointer=P; }
        }
        DragKey=Key;
        return FReply::Handled().SetUserFocus(SharedThis(this),EFocusCause::Mouse).CaptureMouse(SharedThis(this));
    }

    virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
    {
        if(!HasMouseCapture()||Studio->Busy()) return FReply::Unhandled();
        const FVector2D Pixels=G.GetLocalSize();
        const FVector2D Diff=G.AbsoluteToLocal(E.GetScreenSpacePosition())-G.AbsoluteToLocal(E.GetLastScreenSpacePosition());
        const FVector2D Delta(Diff.X/FMath::Max(1.,Pixels.X),Diff.Y/FMath::Max(1.,Pixels.Y));
        auto& Frame=Studio->Look.Frame;
        if(Studio->bAdjustBackground)
        {
            auto* L=Studio->ActiveLayer();
            if(!L||L->bLocked) return FReply::Handled();
            const FVector2D P=G.AbsoluteToLocal(E.GetScreenSpacePosition())/Pixels;
            const FVector2D Travel=P-StartPointer;
            bSnapX=bSnapY=false;
            if(Corner.IsZero())
            {
                L->Center=StartCenter+Travel;
                if(!E.IsAltDown())
                {
                    FStudioLayerQuad Q;
                    FStudioLayer Unbounded=*L;
                    // Measure visual bounds away from canvas edges so the snap is independent of clipping.
                    Unbounded.Center=FVector2D(.5);
                    FVector2D Half=L->Size*.5;
                    if(LayerQuad(Unbounded,Q)) Half=(Q.Max-Q.Min)*.5;
                    L->Center.X=Snap(L->Center.X,Half.X,8./Pixels.X,bSnapX,Guide.X);
                    L->Center.Y=Snap(L->Center.Y,Half.Y,8./Pixels.Y,bSnapY,Guide.Y);
                }
            }
            else
            {
                const FVector2D Axis=StartSize*Corner;
                const double Scale=FMath::Clamp(1.+FVector2D::DotProduct(Travel,Axis)/Axis.SizeSquared(),
                    .025/FMath::Min(StartSize.X,StartSize.Y),4./FMath::Max(StartSize.X,StartSize.Y));
                L->Size=StartSize*Scale;
                L->Center=StartCenter+(L->Size-StartSize)*Corner*.5;
            }
            L->Normalize();
            Invalidate(EInvalidateWidgetReason::Paint);
        }
        else if(!Studio->CanEditCamera()) return FReply::Handled();
        else if(DragKey==EKeys::RightMouseButton){ Frame.Yaw=FRotator::NormalizeAxis(Frame.Yaw+Delta.X*240); }
        else
        {
            const double Width=3.10*FMath::Tan(FMath::DegreesToRadians(19.))/Frame.Zoom;
            Frame.Pan+=Delta.X*Width;
            Frame.Height+=Delta.Y*Width*9./16.;
            Frame.Normalize();
        }
        return FReply::Handled();
    }

    virtual FReply OnMouseButtonUp(const FGeometry&,const FPointerEvent& E) override
    {
        if(!HasMouseCapture()||E.GetEffectingButton()!=DragKey) return FReply::Unhandled();
        Finish();
        return FReply::Handled().ReleaseMouseCapture();
    }

    virtual void OnMouseCaptureLost(const FCaptureLostEvent&) override { Finish(); }
    virtual FReply OnMouseButtonDoubleClick(const FGeometry&,const FPointerEvent& E) override
    {
        if(!Studio->Busy()&&E.GetEffectingButton()==EKeys::LeftMouseButton)
        { Studio->ResetPreview(); return FReply::Handled(); }
        return FReply::Unhandled();
    }

    virtual FReply OnMouseWheel(const FGeometry&,const FPointerEvent& E) override
    {
        if(Studio->Busy()) return FReply::Unhandled();
        const float Scale=FMath::Pow(1.13f,E.GetWheelDelta());
        if(Studio->bAdjustBackground)
        {
            Studio->EditLayer(Studio->SelectedLayer,[Scale](FStudioLayer& L){
                if(!L.bLocked) L.Size*=FMath::Clamp<double>(Scale,.025/FMath::Min(L.Size.X,L.Size.Y),4./FMath::Max(L.Size.X,L.Size.Y));
            });
        }
        else if(Studio->CanEditCamera())
        {
            Studio->Look.Frame.Zoom*=Scale;
            Studio->Look.Frame.Normalize();
            Studio->ScheduleSave();
        }
        return FReply::Handled();
    }
private:
    void Finish()
    {
        if(!DragKey.IsValid()) return;
        DragKey=FKey();
        Studio->ScheduleSave();
        bSnapX=bSnapY=false;
    }
    bool LayerQuad(const FStudioLayer& L,FStudioLayerQuad& Q) const
    {
        const FIntPoint Extent=Studio->SourceSizes.FindRef(L.Id);
        return StudioLayerQuad(L,Extent.X>0?Extent:FIntPoint(1920,1080),Q);
    }
    static double Snap(double Center,double Half,double Threshold,bool& Snapped,double& GuideOut)
    {
        double Best=Threshold,Offset=0;
        for(double Mark:{0.,.5,1.}) for(double Point:{Center-Half,Center,Center+Half})
            if(FMath::Abs(Mark-Point)<Best)
            { Offset=Mark-Point; Best=FMath::Abs(Offset); GuideOut=Mark; Snapped=true; }
        return Center+Offset;
    }
    AStudioMode* Studio=nullptr;
    FVector2D StartCenter,StartSize,StartPointer,Corner,Guide;
    bool bSnapX=false,bSnapY=false;
    FKey DragKey;
};

TSharedRef<SWidget> AStudioMode::BuildPreview()
{
    return SNew(SStudioPreview).Studio(this);
}

class FStudioLayerDrag : public FDragDropOperation
{
public:
    DRAG_DROP_OPERATOR_TYPE(FStudioLayerDrag,FDragDropOperation)
    FGuid Id;
    FString Name;
    void Initialize(){ Construct(); }
    virtual TSharedPtr<SWidget> GetDefaultDecorator() const override
    {
        return SNew(SBorder).BorderImage(&Card).Padding(8)[Label(FText::FromString(Name))];
    }
};

class SStudioLayerOrder : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SStudioLayerOrder){}
        SLATE_ARGUMENT(AStudioMode*,Studio)
        SLATE_ARGUMENT(int32,Row)
        SLATE_DEFAULT_SLOT(FArguments,Content)
    SLATE_END_ARGS()
    void Construct(const FArguments& Args){ Studio=Args._Studio; Row=Args._Row; ChildSlot[Args._Content.Widget]; }
    virtual FReply OnMouseButtonDown(const FGeometry&,const FPointerEvent& E) override
    {
        const int32 Index=Studio->Look.Layers.Num()-1-Row;
        if(E.GetEffectingButton()!=EKeys::LeftMouseButton||!Studio->Look.Layers.IsValidIndex(Index)||Studio->Busy())
            return FReply::Unhandled();
        Pending=Studio->Look.Layers[Index].Id;
        Studio->SelectLayer(Pending);
        if(Studio->Look.Layers[Index].bLocked) return FReply::Handled();
        return FReply::Handled().DetectDrag(SharedThis(this),EKeys::LeftMouseButton);
    }
    virtual FReply OnDragDetected(const FGeometry&,const FPointerEvent&) override
    {
        auto* L=Studio->FindLayer(Pending);
        if(!L||L->bLocked||Studio->Busy()||Studio->Look.Layers.Num()<2) return FReply::Unhandled();
        auto Drag=MakeShared<FStudioLayerDrag>();
        Drag->Id=Pending; Drag->Name=L->Name;
        Drag->Initialize();
        return FReply::Handled().BeginDragDrop(Drag);
    }
    virtual FReply OnDragOver(const FGeometry& G,const FDragDropEvent& E) override
    {
        const auto Drag=E.GetOperationAs<FStudioLayerDrag>();
        if(!Drag) return FReply::Unhandled();
        const bool bAbove=IsAbove(G,E);
        SetDropMarker(DropIndex(Drag->Id,bAbove)==INDEX_NONE?0:bAbove?-1:1);
        return FReply::Handled();
    }
    virtual void OnDragLeave(const FDragDropEvent&) override { SetDropMarker(0); }
    virtual FReply OnDrop(const FGeometry& G,const FDragDropEvent& E) override
    {
        SetDropMarker(0);
        const auto Drag=E.GetOperationAs<FStudioLayerDrag>();
        if(!Drag) return FReply::Unhandled();
        if(const int32 Index=DropIndex(Drag->Id,IsAbove(G,E));Index!=INDEX_NONE) Studio->MoveLayer(Drag->Id,Index);
        return FReply::Handled();
    }
    virtual int32 OnPaint(const FPaintArgs& Args,const FGeometry& G,const FSlateRect& Cull,
        FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool Enabled) const override
    {
        Layer=SCompoundWidget::OnPaint(Args,G,Cull,Out,Layer,Style,Enabled);
        if(DropMarker)
        {
            const FVector2D Size=G.GetLocalSize();
            const float Y=DropMarker<0?1.5f:float(Size.Y)-1.5f;
            FSlateDrawElement::MakeLines(Out,++Layer,G.ToPaintGeometry(),TArray<FVector2f>{{1,Y},{float(Size.X)-1,Y}},
                ESlateDrawEffect::None,Mint,true,2.f);
        }
        return Layer;
    }
private:
    static bool IsAbove(const FGeometry& G,const FDragDropEvent& E)
    { return G.AbsoluteToLocal(E.GetScreenSpacePosition()).Y<G.GetLocalSize().Y*.5; }
    int32 DropIndex(FGuid Id,bool bAbove) const
    {
        const auto& Layers=Studio->Look.Layers;
        const int32 Target=Layers.Num()-1-Row;
        if(Studio->Busy()||!Layers.IsValidIndex(Target)) return INDEX_NONE;
        const int32 Source=Layers.IndexOfByPredicate([Id](const auto& L){return L.Id==Id&&!L.bLocked;});
        if(Source==INDEX_NONE||Source==Target) return INDEX_NONE;
        // The array runs bottom to top. Compute the gap, then account for removing the source.
        const int32 Gap=Target+(bAbove?1:0);
        const int32 Index=Gap-(Source<Gap?1:0);
        return Index==Source?INDEX_NONE:Index;
    }
    void SetDropMarker(int32 Marker)
    {
        if(DropMarker==Marker) return;
        DropMarker=Marker;
        Invalidate(EInvalidateWidgetReason::Paint);
    }
    AStudioMode* Studio=nullptr;
    int32 Row=0;
    int32 DropMarker=0;
    FGuid Pending;
};

bool AStudioMode::BindWindow(const FStudioWindowChoice& Choice,FGuid Replace)
{
    if(Busy()) return false;
    const auto Type=Choice.bDisplay?EStudioLayerType::Display:EStudioLayerType::Window;
    auto* L=FindLayer(Replace);
    if(Replace.IsValid()&&(!L||L->bLocked||L->Type!=Type)) return false;
    if(!L)
    {
        int32 Count=0;
        for(const auto& Other:Look.Layers) if(Other.IsLiveCapture()) ++Count;
        if(Count>=FStudioLibrary::MaxLiveCaptures){ BackgroundMessage=TEXT("窗口和屏幕合计最多添加 5 个捕捉图层"); return false; }
        if(Look.Layers.Num()>=FStudioLibrary::MaxLayers){ BackgroundMessage=TEXT("最多添加 8 个图层"); return false; }
    }
    if(!WindowCapture) WindowCapture=MakeShared<FStudioWindowCapture>();
    const FGuid Key=FGuid::NewGuid();
    if(!WindowCapture->Select(Key,Choice,BackgroundMessage)) return false;
    if(!L)
    {
        L=&Look.Layers.AddDefaulted_GetRef();
        L->Id=FGuid::NewGuid();
        L->Type=Type;
        L->Name=Choice.Title.Left(80);
        L->Size=FVector2D(.8);
    }
    L->WindowSelection=Key;
    L->WindowLabel=Choice.Label().ToString();
    SelectLayer(L->Id);
    ScheduleSave();
    return true;
}

void AStudioMode::ChooseCapture(bool bDisplay,FGuid Replace)
{
    if(Busy()) return;
    if(auto Existing=WindowPicker.Pin()) { Existing->BringToFront(); return; }
    auto Picker=SNew(SWindow).Title(T(bDisplay?TEXT("选择屏幕"):TEXT("选择应用窗口"))).ClientSize(FVector2D(550,420))
        .SupportsMaximize(false).SupportsMinimize(false);
    WindowPicker=Picker;
    Picker->SetOnWindowClosed(FOnWindowClosed::CreateWeakLambda(this,[this](const TSharedRef<SWindow>&){WindowPicker.Reset();}));
    TWeakPtr<SWindow> Weak=Picker;
    const auto Choices=bDisplay?FStudioWindowCapture::Displays():FStudioWindowCapture::Choices(true);
    auto List=SNew(SScrollBox);
    for(const auto& Choice:Choices)
    {
        const auto Icon=Choice.IconBGRA.IsEmpty()?TSharedPtr<FSlateDynamicImageBrush>():
            FSlateDynamicImageBrush::CreateWithImageData(FName(FGuid::NewGuid().ToString()),FVector2D(16),Choice.IconBGRA);
        List->AddSlot().Padding(0,0,0,5)
            [SNew(SButton).ButtonStyle(&ButtonStyle(false)).ContentPadding(8)
                .OnClicked_Lambda([this,Replace,Choice,Weak]{
                    BindWindow(Choice,Replace);
                    if(auto W=Weak.Pin()) W->RequestDestroyWindow();
                    return FReply::Handled();
                })
                [SNew(SHorizontalBox)
                    +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)
                    [Icon?StaticCastSharedRef<SWidget>(SNew(SImage).Image_Lambda([Icon]{return Icon.Get();})):Label(T(TEXT("▣")))]
                    +SHorizontalBox::Slot().VAlign(VAlign_Center)[Label(Choice.Label())]]];
    }
    if(Choices.IsEmpty()) List->AddSlot()[Label(T(bDisplay?TEXT("没有找到可用屏幕。"):TEXT("无可用窗口，请打开目标应用后重试。")))];
    Picker->SetContent(SNew(SBorder).BorderImage(&Card).Padding(14)
        [SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)
            [SNew(STextBlock).Text(T(bDisplay?TEXT("会展示整块屏幕（包括通知）。避免让工作台或 OBS 预览出现在所选屏幕上。"):
                TEXT("所选窗口立即上屏，不含声音。")))
                .ColorAndOpacity(FSlateColor(Muted)).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular",12))]
        +SVerticalBox::Slot()[List]]);
    FSlateApplication::Get().AddWindow(Picker);
}

TSharedRef<SWidget> AStudioMode::BuildLayersUI()
{
    auto Box=SNew(SVerticalBox);
    const auto Row=[](const TSharedRef<SVerticalBox>& Parent,TSharedRef<SWidget> Child){
        Parent->AddSlot().AutoHeight().Padding(0,0,0,5)[Child];
    };
    const auto Text=[](TFunction<FText()> Fn){return TAttribute<FText>::CreateLambda(MoveTemp(Fn));};
    const auto Active=[](TFunction<bool()> Fn){return TAttribute<bool>::CreateLambda(MoveTemp(Fn));};
    const auto Available=Active([this]{return !Busy();});
    const auto Editable=Active([this]{const auto* L=ActiveLayer(); return !Busy()&&L&&!L->bLocked;});
    Row(Box,SNew(SHorizontalBox)
        +SHorizontalBox::Slot().Padding(0,0,4,0)[Button(T(TEXT("＋ 图片")),[this]{SelectFile(EFile::Picture);},true,Available)]
        +SHorizontalBox::Slot().Padding(0,0,4,0)[Button(T(TEXT("＋ 窗口")),[this]{ChooseCapture(false);},true,Available)]
        +SHorizontalBox::Slot()[Button(T(TEXT("＋ 屏幕")),[this]{ChooseCapture(true);},true,Available)]);
    Row(Box,SNew(SComboButton).ButtonContent()[Label(T(TEXT("快速布局")))]
        .OnGetMenuContent_Lambda([this]()->TSharedRef<SWidget>{
            auto Menu=SNew(SVerticalBox);
            const TCHAR* Modes[]={TEXT("聊天 · 图片铺满"),TEXT("内容直播 · 捕捉画面铺满"),TEXT("演示 · 捕捉画面靠左")};
            for(int32 I=0;I<3;++I) Menu->AddSlot().AutoHeight().Padding(3)[Button(T(Modes[I]),[this,I]{
                FSlateApplication::Get().DismissAllMenus(); ApplyLayout(I);
            })];
            return Menu;
        }));
    Row(Box,Button(T(TEXT("VRM 角色 · 固定最前")),[this]{SelectLayer({}); ActiveTab=2;}));
    for(int32 I=0;I<FStudioLibrary::MaxLayers;++I)
    {
        const auto Get=[this,I]()->FStudioLayer*{
            const int32 Index=Look.Layers.Num()-1-I;
            return Look.Layers.IsValidIndex(Index)?&Look.Layers[Index]:nullptr;
        };
        const auto Unlocked=Active([this,Get]{const auto* L=Get(); return L&&!L->bLocked&&!Busy();});
        const auto CanReorder=Active([this,Unlocked]{return Unlocked.Get()&&Look.Layers.Num()>1;});
        const auto Status=[this,Get]{const auto* L=Get(); return L?LayerStatus(*L):FString();};
        const auto ShortStatus=[](FString State){
            int32 Split;
            if(State.FindChar(TEXT('·'),Split)) State=State.Left(Split).TrimEnd();
            if(State.StartsWith(TEXT("等待"))||State.StartsWith(TEXT("加载图片"))) return FString(TEXT("等待中"));
            return State.Len()>5?FString(TEXT("加载失败")):State;
        };
        auto Name=Label(Text([Get]{const auto* L=Get(); return L?FText::FromString(L->Name):FText();}),11,
            TAttribute<FSlateColor>::CreateLambda([this,Get]{
                const auto* L=Get(); return FSlateColor(L&&L->Id==SelectedLayer?Mint:Ink);
            }));
        Name->SetOverflowPolicy(ETextOverflowPolicy::Ellipsis);
        auto Delete=IconButton(EStudioIcon::Delete,false,T(TEXT("删除图层")),[this,Get]{
            if(const auto* L=Get()) RemoveLayer(L->Id);
        },Unlocked);
        // The next row shifts up immediately after deletion.
        Delete->SetOnMouseDoubleClick(FPointerEventHandler::CreateLambda(
            [](const FGeometry&,const FPointerEvent&){return FReply::Handled();}));
        // Keep row spacing inside its hit area so drops between rows work too.
        Box->AddSlot().AutoHeight()
        [SNew(SStudioLayerOrder).Studio(this).Row(I)
            .Visibility_Lambda([Get]{return Get()?EVisibility::Visible:EVisibility::Collapsed;})
            [SNew(SBox).Padding(0,2,0,3)
            [SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth().Padding(0,0,3,0)
                [SNew(SBorder).BorderImage(&ButtonStyle(false).Normal)
                    .Padding(FMargin(4,0)).VAlign(VAlign_Center).HAlign(HAlign_Center)
                    .Cursor_Lambda([CanReorder]{return CanReorder.Get()?EMouseCursor::GrabHand:EMouseCursor::Default;})
                    .ToolTipText(Text([CanReorder]{return CanReorder.Get()?T(TEXT("拖动排序")):FText::GetEmpty();}))
                    [SNew(SStudioIcon).Kind(EStudioIcon::Grip).Active(CanReorder)]]
                +SHorizontalBox::Slot().AutoWidth().Padding(0,0,3,0)
                [IconButton(EStudioIcon::Eye,Active([Get]{const auto* L=Get(); return L&&L->bVisible;}),
                    Text([Get]{const auto* L=Get(); return T(L&&L->bVisible?TEXT("隐藏图层"):TEXT("显示图层"));}),
                    [this,Get]{if(auto* L=Get()) EditLayer(L->Id,[](auto& S){S.bVisible=!S.bVisible;});},Available)]
                +SHorizontalBox::Slot().AutoWidth().Padding(0,0,4,0)
                [IconButton(EStudioIcon::Lock,Active([Get]{const auto* L=Get(); return L&&L->bLocked;}),
                    Text([Get]{const auto* L=Get(); return T(L&&L->bLocked?TEXT("解锁图层"):TEXT("锁定图层"));}),
                    [this,Get]{if(auto* L=Get()) EditLayer(L->Id,[](auto& S){S.bLocked=!S.bLocked;});},Available)]
                +SHorizontalBox::Slot().Padding(0,0,4,0)
                [SNew(SBorder).BorderImage(&ButtonStyle(false).Normal).Padding(FMargin(8,3)).VAlign(VAlign_Center)
                    .Cursor_Lambda([CanReorder]{return CanReorder.Get()?EMouseCursor::GrabHand:EMouseCursor::Default;})
                    .ToolTipText(Text([Get,Unlocked,CanReorder]{
                        const auto* L=Get();
                        if(!L) return FText::GetEmpty();
                        if(!Unlocked.Get()) return FText::FromString(L->Name);
                        return FText::FromString(L->Name+(CanReorder.Get()?TEXT("\n双击重命名 · 拖动排序"):TEXT("\n双击重命名")));
                    }))
                    .OnMouseDoubleClick_Lambda([this,Get,Unlocked](const FGeometry&,const FPointerEvent& E){
                        if(E.GetEffectingButton()!=EKeys::LeftMouseButton||!Unlocked.Get()) return FReply::Unhandled();
                        const auto* L=Get();
                        OpenNameDialog(TEXT("图层名称"),L->Name,[this,Id=L->Id](const FString& Value){
                            const FString NewName=Value.TrimStartAndEnd();
                            if(NewName.IsEmpty()||NewName.Len()>80)
                            { SceneMessage=TEXT("图层名称需为 1–80 个字符"); return false; }
                            SceneMessage.Reset();
                            EditLayer(Id,[&](auto& Item){if(!Item.bLocked) Item.Name=NewName;});
                            return true;
                        });
                        return FReply::Handled();
                    })
                    [Name]]
                +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [SNew(SBox).Padding(3,0,7,0)
                    .Visibility_Lambda([Status]{return Status().IsEmpty()?EVisibility::Collapsed:EVisibility::Visible;})
                    .ToolTipText(Text([Status,ShortStatus]{
                        const FString Full=Status();
                        return Full==ShortStatus(Full)?FText::GetEmpty():FText::FromString(Full);
                    }))
                    [Label(Text([Status,ShortStatus]{return FText::FromString(TEXT("● ")+ShortStatus(Status()));}),
                        9,TAttribute<FSlateColor>::CreateLambda([Status,ShortStatus]{
                        const FString State=ShortStatus(Status());
                        return FSlateColor(State==TEXT("捕捉中")?Mint:State==TEXT("已隐藏")?Muted:Warn);
                    }))]]
                +SHorizontalBox::Slot().AutoWidth()[Delete]]]];
    }
    Row(Box,Button(T(TEXT("纯色底 · 固定最底")),[this]{SelectLayer({}); bAdjustBackground=true;},false,Available,
        Active([this]{return !SelectedLayer.IsValid();})));
    auto Solid=SNew(SVerticalBox);
    const TPair<const TCHAR*,FLinearColor> Colors[]={{TEXT("绿"),FLinearColor::Green},{TEXT("蓝"),FLinearColor::Blue},
        {TEXT("白"),FLinearColor::White},{TEXT("黑"),FLinearColor::Black}};
    auto Chips=SNew(SHorizontalBox);
    for(const auto& Entry:Colors)
    {
        const auto Color=Entry.Value;
        Chips->AddSlot().Padding(0,0,4,0)[Button(T(Entry.Key),[this,Color]{ApplyColor(Color);},false,Available,
            Active([this,Color]{return Look.Color==Color;}))];
    }
    Row(Solid,Chips);
    Row(Solid,SNew(SHorizontalBox)
        +SHorizontalBox::Slot().Padding(0,0,5,0)
        [SNew(SEditableTextBox).SelectAllTextWhenFocused(true)
            .Text(Text([this]{
                const FColor Color=Look.Color.ToFColorSRGB();
                return FText::FromString(FString::Printf(TEXT("#%02X%02X%02X"),Color.R,Color.G,Color.B));
            }))
            .OnTextCommitted_Lambda([this](const FText& Entry,ETextCommit::Type Why){
                if(Why==ETextCommit::OnCleared||Busy()) return;
                FString Hex=Entry.ToString().TrimStartAndEnd();
                Hex.RemoveFromStart(TEXT("#"));
                bool Valid=Hex.Len()==6;
                for(const TCHAR Ch:Hex) Valid&=FChar::IsHexDigit(Ch);
                if(Valid) ApplyColor(FLinearColor::FromSRGBColor(FColor::FromHex(Hex)));
                else BackgroundMessage=TEXT("请输入六位 HEX 颜色，例如 #00FF00");
            })]
        +SHorizontalBox::Slot().AutoWidth()[Button(T(TEXT("选色")),[this]{CustomColor();},false,Available)]);
    auto Properties=SNew(SVerticalBox);
    Row(Properties,SNew(SBox).Visibility_Lambda([this]{return ActiveLayer()?EVisibility::Collapsed:EVisibility::Visible;})[Solid]);

    auto Details=SNew(SVerticalBox);
    const auto Source=Text([this]{
        if(const auto* L=ActiveLayer()) return FText::FromString(L->IsLiveCapture()?L->WindowLabel:L->Path);
        return FText();
    });
    auto SourceLabel=Label(Source,10,FSlateColor(Mint));
    SourceLabel->SetOverflowPolicy(ETextOverflowPolicy::Ellipsis);
    Row(Details,SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)[Label(T(TEXT("来源")),10,FSlateColor(Muted))]
        +SHorizontalBox::Slot()[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
            .Padding(0).Cursor(EMouseCursor::Hand).IsEnabled(Editable)
            .ToolTipText(Text([Source]{return FText::FromString(Source.Get().ToString()+TEXT("\n更换来源"));}))
            .OnMouseButtonDown_Lambda([this](const FGeometry&,const FPointerEvent& E){
                auto* L=ActiveLayer();
                if(!L||L->bLocked||E.GetEffectingButton()!=EKeys::LeftMouseButton) return FReply::Unhandled();
                if(L->IsLiveCapture()) ChooseCapture(L->Type==EStudioLayerType::Display,L->Id);
                else SelectFile(EFile::Picture,L->Id);
                return FReply::Handled();
            })[SourceLabel]]);
    Row(Details,SNew(SHorizontalBox)
        +SHorizontalBox::Slot().Padding(0,0,4,0)[SNew(SComboButton).IsEnabled(Editable)
            .ButtonContent()[Label(Text([this]{return T(FitLabel(ActiveLayer()?ActiveLayer()->Fit:EStudioFit::Fit));}))]
            .OnGetMenuContent_Lambda([this]()->TSharedRef<SWidget>{
                auto Menu=SNew(SVerticalBox);
                for(EStudioFit Fit:{EStudioFit::Fill,EStudioFit::Fit,EStudioFit::Stretch})
                    Menu->AddSlot().AutoHeight().Padding(3)[Button(T(FitLabel(Fit)),[this,Fit]{
                        FSlateApplication::Get().DismissAllMenus();
                        EditLayer(SelectedLayer,[Fit](auto& L){if(!L.bLocked){L.Fit=Fit; L.bOverflowFill=false;}});
                    })];
                return Menu;
            })]
        +SHorizontalBox::Slot()[Button(T(TEXT("重置位置和裁剪")),[this]{ResetPreview();},false,Editable)]);
    auto Cursor=Button(Text([this]{auto* L=ActiveLayer();return T(L&&L->bCursor?TEXT("隐藏指针"):TEXT("捕捉指针"));}),
        [this]{EditLayer(SelectedLayer,[](auto& L){if(!L.bLocked) L.bCursor=!L.bCursor;});},false,Editable);
    Cursor->SetVisibility(TAttribute<EVisibility>::CreateLambda([this]{
        const auto* L=ActiveLayer();return L&&L->IsLiveCapture()?EVisibility::Visible:EVisibility::Collapsed;
    }));
    Row(Details,Cursor);
    const auto Value=[this,Editable](const TCHAR* Title,TFunction<double(const FStudioLayer&)> Get,
                                    TFunction<void(FStudioLayer&,double)> Set,float Min,float Max){
        return SNew(SHorizontalBox)
            +SHorizontalBox::Slot().VAlign(VAlign_Center).Padding(0,0,4,0)[Label(T(Title),10)]
            +SHorizontalBox::Slot().MaxWidth(74)
            [SNew(SNumericEntryBox<float>).IsEnabled(Editable).AllowSpin(false).MinValue(Min).MaxValue(Max)
                .MinFractionalDigits(TOptional<int32>(0)).MaxFractionalDigits(TOptional<int32>(1))
                .Value_Lambda([this,Get]()->TOptional<float>{const auto* L=ActiveLayer();return L?TOptional<float>(Get(*L)*100):TOptional<float>();})
                .OnValueCommitted_Lambda([this,Set](float V,ETextCommit::Type Why){
                    if(Why!=ETextCommit::OnCleared) EditLayer(SelectedLayer,[&](auto& L){if(!L.bLocked) Set(L,V/100.);});
                })];
    };
    Row(Details,Label(T(TEXT("位置、大小和裁剪（%）")),10,FSlateColor(Muted)));
    Row(Details,Value(TEXT("中心 X"),[](const auto& L){return L.Center.X;},[](auto& L,double V){L.Center.X=V;},-50,150));
    Row(Details,Value(TEXT("中心 Y"),[](const auto& L){return L.Center.Y;},[](auto& L,double V){L.Center.Y=V;},-50,150));
    Row(Details,Value(TEXT("宽度"),[](const auto& L){return L.Size.X;},[](auto& L,double V){L.Size.X=V;},2.5,400));
    Row(Details,Value(TEXT("高度"),[](const auto& L){return L.Size.Y;},[](auto& L,double V){L.Size.Y=V;},2.5,400));
    Row(Details,Value(TEXT("不透明度"),[](const auto& L){return L.Opacity;},[](auto& L,double V){L.Opacity=V;},0,100));
    const TCHAR* CropNames[]={TEXT("裁剪左边"),TEXT("裁剪上边"),TEXT("裁剪右边"),TEXT("裁剪下边")};
    for(int32 I=0;I<4;++I)
        Row(Details,Value(CropNames[I],[I](const auto& L){return L.Crop[I];},
            [I](auto& L,double V){L.Crop[I]=FMath::Min(V,.95-L.Crop[(I+2)%4]);},0,95));
    Row(Properties,SNew(SBox).Visibility_Lambda([this]{return ActiveLayer()?EVisibility::Visible:EVisibility::Collapsed;})[Details]);
    Row(Box,SNew(SBox).Visibility_Lambda([this]{return BackgroundMessage.IsEmpty()?EVisibility::Collapsed:EVisibility::Visible;})
        [Label(Text([this]{return FText::FromString(BackgroundMessage);}),10,FSlateColor(Warn))]);
    return SNew(SScrollBox)
        +SScrollBox::Slot().AutoSize()[Box]
        +SScrollBox::Slot().FillSize(1)[SNew(SSpacer)]
        +SScrollBox::Slot().AutoSize()[Properties];
}

void AStudioMode::SelectFile(EFile Kind,FGuid Replace)
{
    if(Kind==EFile::Avatar&&Busy()) return;
    if(Kind==EFile::Picture&&(bSceneLoading||bModelLoading)) return;
    WCHAR File[8192]={};
    OPENFILENAMEW Dialog={};
    Dialog.lStructSize=sizeof(Dialog);
    Dialog.hwndOwner=OwnerWindow();
    Dialog.lpstrFile=File;
    Dialog.nMaxFile=UE_ARRAY_COUNT(File);
    Dialog.lpstrFilter=Kind==EFile::Video?L"Video\0*.mp4;*.avi;*.mov;*.mkv\0":
        Kind==EFile::Picture?L"PNG / JPEG / WebP\0*.png;*.jpg;*.jpeg;*.webp\0":L"VRM Avatar\0*.vrm\0";
    Dialog.Flags=OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
    if(!GetOpenFileNameW(&Dialog)) return;
    switch(Kind)
    {
        case EFile::Video: Tracker.Start(File,0); break;
        case EFile::Picture: RequestPicture(FPaths::ConvertRelativePathToFull(File),Replace); break;
        case EFile::Avatar: RequestAvatar(FPaths::ConvertRelativePathToFull(File)); break;
    }
}

void AStudioMode::HandleDrop(const TArray<FString>& Files)
{
    if(Files.Num()!=1){ SceneMessage=TEXT("每次拖入一个 VRM 或背景图片"); return; }
    const FString Path=FPaths::ConvertRelativePathToFull(Files[0]);
    const FString Ext=FPaths::GetExtension(Path).ToLower();
    if(Ext==TEXT("vrm"))
    {
        ActiveTab=0; bInspector=true; bAdjustBackground=false;
        if(!Busy()) RequestAvatar(Path);
        else SceneMessage=TEXT("正在加载，请稍后再拖入角色");
    }
    else if(Ext==TEXT("png")||Ext==TEXT("jpg")||Ext==TEXT("jpeg")||Ext==TEXT("webp"))
    {
        ActiveTab=3; bInspector=true;
        if(!bModelLoading&&!bSceneLoading) RequestPicture(Path);
        else SceneMessage=TEXT("正在加载，请稍后再拖入图片");
    }
    else SceneMessage=TEXT("只接受 .vrm、.png、.jpg/.jpeg 或 .webp");
}

void AStudioMode::CustomColor(bool bLight)
{
    static COLORREF Palette[16]={};
    CHOOSECOLORW Dialog={};
    Dialog.lStructSize=sizeof(Dialog);
    Dialog.hwndOwner=OwnerWindow();
    Dialog.lpCustColors=Palette;
    Dialog.Flags=CC_RGBINIT|CC_FULLOPEN;
    FColor Color=(bLight?Look.LightColor:Look.Color).ToFColorSRGB();
    Dialog.rgbResult=RGB(Color.R,Color.G,Color.B);
    if(!ChooseColorW(&Dialog)||Busy()) return;
    const FLinearColor Picked=FLinearColor::FromSRGBColor(FColor(GetRValue(Dialog.rgbResult),GetGValue(Dialog.rgbResult),GetBValue(Dialog.rgbResult)));
    if(bLight){ Look.LightColor=Picked; ScheduleSave(); }
    else ApplyColor(Picked);
}

void AStudioMode::ToggleOutput()
{
    if(auto Existing=Output.Pin()){ Existing->RequestDestroyWindow(); return; }
    auto Window=SNew(SWindow).Title(T(TEXT("VRMLiveCasting - OBS")))
        .ClientSize(FVector2D(1920,1080)).IsTopmostWindow(false).FocusWhenFirstShown(false)
        .SizingRule(ESizingRule::UserSized).ShouldPreserveAspectRatio(true)
        [SNew(SStudioImage).Image(&Image)];
    Output=Window;
    Window->SetOnWindowClosed(FOnWindowClosed::CreateWeakLambda(this,[this](const TSharedRef<SWindow>&){Output.Reset();}));
    FSlateApplication::Get().AddWindow(Window);
}

FReply AStudioMode::HandleHotkey(const FKeyEvent& E)
{
    const FKey Pressed=E.GetKey();
    if(Pressed==EKeys::F6&&!E.IsRepeat()){ Calibrate(); return FReply::Handled(); }
    for(int32 I=0;I<UE_ARRAY_COUNT(ExpressionKeys);++I)
        if(Pressed==ExpressionKeys[I]){ Tracker.Expression=Expressions[I]; return FReply::Handled(); }
    return FReply::Unhandled();
}

void AStudioMode::OpenNameDialog(const FString& Title,const FString& Initial,TFunction<bool(const FString&)> Accept)
{
    auto& Slate=FSlateApplication::Get();
    auto Window=SNew(SWindow).Title(FText::FromString(Title)).SizingRule(ESizingRule::Autosized)
        .SupportsMaximize(false).SupportsMinimize(false).IsTopmostWindow(false);
    TWeakPtr<SWindow> Weak=Window;
    PendingName=Initial;
    SceneMessage.Reset();
    auto Submit=[this,Weak,Accept]{
        if(Accept(PendingName)) if(auto Pinned=Weak.Pin()) Pinned->RequestDestroyWindow();
    };
    auto Edit=SNew(SEditableTextBox).Text(FText::FromString(Initial)).SelectAllTextWhenFocused(true)
        .OnTextChanged_Lambda([this](const FText& Text){PendingName=Text.ToString();})
        .OnTextCommitted_Lambda([Submit](const FText&,ETextCommit::Type Commit){if(Commit==ETextCommit::OnEnter) Submit();});
    Window->SetContent(
        SNew(SBorder).BorderImage(&Chrome).Padding(16)
        [
            SNew(SBox).WidthOverride(340)
            [
                SNew(SVerticalBox)
                +SVerticalBox::Slot().AutoHeight()[Label(FText::FromString(Title),12,FSlateColor(Ink),true)]
                +SVerticalBox::Slot().AutoHeight().Padding(0,10)[Edit]
                +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)
                [Label(TAttribute<FText>::CreateLambda([this]{return FText::FromString(SceneMessage);}),10,FSlateColor(Warn))]
                +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
                [
                    SNew(SHorizontalBox)
                    +SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)
                    [Button(T(TEXT("取消")),[Weak]{if(auto Pinned=Weak.Pin()) Pinned->RequestDestroyWindow();})]
                    +SHorizontalBox::Slot().AutoWidth()
                    [Button(T(TEXT("确定")),Submit,true)]
                ]
            ]
        ]);
    Window->SetWidgetToFocusOnActivate(Edit);
    Slate.AddModalWindow(Window,Slate.GetActiveTopLevelWindow());
}

void AStudioMode::ConfirmSceneSwitch(FGuid Id)
{
    if(Id.IsValid()&&Id==Library.Selected) return;
    if(!IsDirty()){ SwitchScene(Id); return; }
    bool Continue=false, SaveAs=false;
    auto& Slate=FSlateApplication::Get();
    auto Window=SNew(SWindow).Title(T(TEXT("未保存的修改"))).SizingRule(ESizingRule::Autosized)
        .SupportsMaximize(false).SupportsMinimize(false);
    TWeakPtr<SWindow> Weak=Window;
    auto Close=[Weak]{if(auto Pinned=Weak.Pin()) Pinned->RequestDestroyWindow();};
    Window->SetContent(SNew(SBorder).BorderImage(&Chrome).Padding(16)
    [
        SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Label(T(TEXT("切换前保存修改？")),12,FSlateColor(Ink),true)]
        +SVerticalBox::Slot().AutoHeight()
        [
            SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)[Button(T(TEXT("取消")),Close)]
            +SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)
            [Button(T(TEXT("放弃修改")),[&]{Continue=true; Close();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)
            [Button(T(TEXT("另存为")),[&]{SaveAs=true; Close();})]
            +SHorizontalBox::Slot().AutoWidth()
            [Button(T(TEXT("保存")),[&]{Continue=SaveScene(Library.Selected); Close();},true,Library.Selected.IsValid())]
        ]
    ]);
    Slate.AddModalWindow(Window,Slate.GetActiveTopLevelWindow());
    if(SaveAs)
        OpenNameDialog(TEXT("另存为场景"),FString(),[&](const FString& Name){Continue=SaveScene(FGuid(),Name);return Continue;});
    if(Continue) SwitchScene(Id);
}

#include "StudioLiveUI.inl"

TSharedRef<SWidget> AStudioMode::BuildUI()
{
    const auto Available=TAttribute<bool>::CreateLambda([this]{return !Busy();});
    const auto Text=[](auto Fn){return TAttribute<FText>::CreateLambda(MoveTemp(Fn));};
    const auto Active=[](auto Fn){return TAttribute<bool>::CreateLambda(MoveTemp(Fn));};
    const auto Wrapped=[&](TAttribute<FText> Value){
        auto Widget=Label(Value,10,FSlateColor(Muted));
        Widget->SetAutoWrapText(true);
        return Widget;
    };
    const auto Row=[](const TSharedRef<SVerticalBox>& Box,const TSharedRef<SWidget>& Widget){
        Box->AddSlot().AutoHeight().Padding(0,0,0,9)[Widget];
    };
    auto Scalar=[&](const TCHAR* Caption,float& Value,float Min,float Max,float Default){
        auto* Ptr=&Value;
        auto Apply=[=,this](float Number){
            if(Busy()||!FMath::IsFinite(Number)) return;
            *Ptr=FMath::Clamp(Number,Min,Max);
            ScheduleSave();
        };
        auto EditText=Text([Ptr]{return FText::FromString(FString::Printf(TEXT("%.2f"),*Ptr));});
        return SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[Label(T(Caption),10,FSlateColor(Muted))]
            +SVerticalBox::Slot().AutoHeight()
            [
                SNew(SHorizontalBox)
                +SHorizontalBox::Slot().VAlign(VAlign_Center).Padding(0,0,9,0)
                [
                    SNew(SBorder).Padding(0).BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
                    .OnMouseDoubleClick_Lambda([Apply,Default](const FGeometry&,const FPointerEvent&){Apply(Default);return FReply::Handled();})
                    [
                        SNew(SSlider).SliderHandleColor(Mint).ToolTipText(T(TEXT("双击恢复默认")))
                        .Value_Lambda([=]{return (*Ptr-Min)/(Max-Min);})
                        .OnValueChanged_Lambda([=](float Unit){Apply(FMath::Lerp(Min,Max,Unit));})
                    ]
                ]
                +SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SBox).WidthOverride(59)
                    [
                        SNew(SEditableTextBox).Text(EditText).SelectAllTextWhenFocused(true)
                        .OnTextCommitted_Lambda([Apply,Ptr](const FText& Entry,ETextCommit::Type Commit){
                            float Next=*Ptr;
                            if(Commit!=ETextCommit::OnCleared&&FDefaultValueHelper::ParseFloat(Entry.ToString(),Next)) Apply(Next);
                        })
                    ]
                ]
            ];
    };

    auto RolePanel=SNew(SVerticalBox);
    Row(RolePanel,Button(T(TEXT("选择 VRM 模型")),[this]{SelectFile(EFile::Avatar);},true,Available));
    Row(RolePanel,Wrapped(Text([this]{return FText::FromString(!Message.IsEmpty()?Message:
        Avatar?FPaths::GetCleanFilename(Look.Model):TEXT("尚未加载角色"));})));

    auto CapturePanel=SNew(SVerticalBox);
    Row(CapturePanel,SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth()[Button(T(TEXT("−")),[this]{Opt.Camera=FMath::Max(0,Opt.Camera-1); ScheduleSave();})]
        +SHorizontalBox::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
        [Label(Text([this]{return FText::Format(T(TEXT("摄像头  {0}")),FText::AsNumber(Opt.Camera));}))]
        +SHorizontalBox::Slot().AutoWidth()[Button(T(TEXT("+")),[this]{Opt.Camera=FMath::Min(31,Opt.Camera+1); ScheduleSave();})]);
    Row(CapturePanel,SNew(SHorizontalBox)
        +SHorizontalBox::Slot().Padding(0,0,6,0)[Button(T(TEXT("启动摄像头")),[this]{Tracker.Start(TEXT(""),Opt.Camera);},true)]
        +SHorizontalBox::Slot().AutoWidth()[Button(T(TEXT("停止")),[this]{Tracker.Stop();})]);
    Row(CapturePanel,Button(Text([this]{return T(bTrackingDetails?TEXT("−  收起高级选项"):TEXT("+  高级选项"));}),
        [this]{bTrackingDetails=!bTrackingDetails;}));
    auto TrackingDetails=SNew(SVerticalBox);
    Row(TrackingDetails,SNew(SHorizontalBox)
        +SHorizontalBox::Slot().Padding(0,0,6,0)[Button(T(TEXT("视频回放")),[this]{SelectFile(EFile::Video);})]
        +SHorizontalBox::Slot()[Button(T(TEXT("模拟动作")),[this]{Tracker.Start(TEXT("demo"),0);})]);
    Row(TrackingDetails,Button(Text([this]{return T(Opt.Mirror?TEXT("镜像 · 开"):TEXT("镜像 · 关"));}),
                           [this]{Opt.Mirror=!Opt.Mirror; ScheduleSave();},false,true,Active([this]{return Opt.Mirror;})));
    Row(TrackingDetails,Scalar(TEXT("灵敏度"),Opt.Gain,.25f,2,1));
    Row(TrackingDetails,Scalar(TEXT("防抖"),Opt.Smooth,0,1,.45f));
    Row(TrackingDetails,Scalar(TEXT("眨眼阈值"),Opt.Blink,0,.6f,.24f));
    Row(TrackingDetails,Scalar(TEXT("嘴型幅度"),Opt.Mouth,.25f,3,1.25f));
    Row(CapturePanel,SNew(SBox).Visibility_Lambda([this]{return bTrackingDetails?EVisibility::Visible:EVisibility::Collapsed;})[TrackingDetails]);

    auto Camera=SNew(SVerticalBox);
    Row(Camera,Wrapped(Text([this]{return T(bCameraLocked?TEXT("解锁后可调整镜头"):
        TEXT("左键移动 · 右键转向 · 滚轮缩放 · 双击重置"));})));
    auto PresetsRow=SNew(SHorizontalBox);
    const TCHAR* Presets[]={TEXT("大头"),TEXT("胸像"),TEXT("半身"),TEXT("全身")};
    for(int32 I=0;I<UE_ARRAY_COUNT(Presets);++I)
        PresetsRow->AddSlot().Padding(0,0,I==3?0:6,0)
        [Button(T(Presets[I]),[this,I]{ApplyPreset(I);},false,Active([this]{return CanEditCamera();}))];
    Row(Camera,PresetsRow);
    Row(Camera,Scalar(TEXT("光照强度"),Look.Light,0,8,2.2f));
    Row(Camera,SNew(SHorizontalBox)
        +SHorizontalBox::Slot().VAlign(VAlign_Center)[Label(T(TEXT("光照颜色")),10,FSlateColor(Muted))]
        +SHorizontalBox::Slot().AutoWidth()[SNew(SButton).ButtonStyle(&ButtonStyle(false)).ContentPadding(8)
            .IsEnabled(Available)
            .OnClicked_Lambda([this]{CustomColor(true);return FReply::Handled();})
            [SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,9,0)
                [SNew(SBox).WidthOverride(24).HeightOverride(18)
                    [SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush"))
                        .ColorAndOpacity_Lambda([this]{return FSlateColor(Look.LightColor);})]]
                +SHorizontalBox::Slot()[Label(Text([this]{
                    return FText::FromString(TEXT("#")+Look.LightColor.ToFColorSRGB().ToHex().Left(6));
                }))]]]);

    auto Inspector=SNew(SOverlay);
    const TSharedRef<SWidget> Pages[]={RolePanel,CapturePanel,Camera};
    for(int32 I=0;I<UE_ARRAY_COUNT(Pages);++I)
        Inspector->AddSlot()
        [
            SNew(SScrollBox).Visibility_Lambda([this,I]{return ActiveTab==I?EVisibility::Visible:EVisibility::Collapsed;})
            +SScrollBox::Slot()[Pages[I]]
        ];
    Inspector->AddSlot()[SNew(SBox).Visibility_Lambda([this]{
        return ActiveTab==3?EVisibility::Visible:EVisibility::Collapsed;
    })[BuildLayersUI()]];

    auto Fold=SNew(SButton).ButtonStyle(&ButtonStyle(false)).ContentPadding(FMargin(8,20))
        .IsFocusable(false)
        .OnClicked_Lambda([this]{
            bInspector=!bInspector;
            bAdjustBackground=bInspector&&ActiveTab==3;
            return FReply::Handled();
        })
        [Label(Text([this]{return T(bInspector?TEXT("收\n起"):TEXT("展\n开"));}),11,FSlateColor(Mint))];

    auto TabsRow=SNew(SHorizontalBox);
    const TCHAR* Tabs[]={TEXT("角色"),TEXT("动捕"),TEXT("镜头"),TEXT("图层")};
    for(int32 I=0;I<UE_ARRAY_COUNT(Tabs);++I)
        TabsRow->AddSlot().Padding(0,0,I==3?0:4,0)
        [Button(T(Tabs[I]),[this,I]{ActiveTab=I; bAdjustBackground=I==3;},
                false,true,Active([this,I]{return ActiveTab==I;}))];

    auto Faces=SNew(SHorizontalBox);
    for(int32 I=0;I<UE_ARRAY_COUNT(Expressions);++I)
    {
        auto Expression=Button(T(ExpressionLabels[I]),[this,I]{Tracker.Expression=Expressions[I];},
                               false,true,Active([this,I]{return Tracker.Expression==Expressions[I];}));
        Expression->SetToolTipText(FText::Format(T(TEXT("F{0}")),FText::AsNumber(I+1)));
        Faces->AddSlot().AutoWidth().Padding(0,0,5,0)
        [Expression];
    }

    auto SceneMenu=[this]()->TSharedRef<SWidget>{
        auto Box=SNew(SVerticalBox);
        Box->AddSlot().AutoHeight().Padding(3)[Button(T(TEXT("另存为场景")),[this]{
            FSlateApplication::Get().DismissAllMenus();
            OpenNameDialog(TEXT("另存为场景"),FString(),[this](const FString& Name){return SaveScene(FGuid(),Name);});
        })];
        Box->AddSlot().AutoHeight().Padding(3)[Button(T(TEXT("新建空场景")),[this]{
            FSlateApplication::Get().DismissAllMenus(); ConfirmSceneSwitch(FGuid());
        })];
        if(const auto* Scene=Library.Find(Library.Selected))
        {
            const FGuid Id=Scene->Id;
            const FString Name=Scene->Name;
            Box->AddSlot().AutoHeight().Padding(3)[Button(T(TEXT("重命名当前预设")),[this,Id,Name]{
                FSlateApplication::Get().DismissAllMenus();
                OpenNameDialog(TEXT("重命名场景"),Name,[this,Id](const FString& Value){return RenameScene(Id,Value);});
            })];
            Box->AddSlot().AutoHeight().Padding(3)[Button(T(TEXT("删除当前预设")),[this,Id]{
                FSlateApplication::Get().DismissAllMenus();
                if(FMessageDialog::Open(EAppMsgType::YesNo,T(TEXT("删除该预设？当前画面不会改变。")))==EAppReturnType::Yes)
                    RemoveScene(Id);
            })];
        }
        auto Scroll=SNew(SScrollBox);
        for(const auto& Entry:Library.Scenes)
        {
            const FGuid Id=Entry.Id;
            Scroll->AddSlot().Padding(3)
            [Button(FText::FromString(Entry.Name),[this,Id]{FSlateApplication::Get().DismissAllMenus(); ConfirmSceneSwitch(Id);},
                    false,true,Id==Library.Selected)];
        }
        Box->AddSlot().AutoHeight()[SNew(SBox).MaxDesiredHeight(260)[Scroll]];
        return SNew(SBox).MinDesiredWidth(226)[Box];
    };

    auto StatusColor=[this](bool Face){return TAttribute<FSlateColor>::CreateLambda([this,Face]{
        return FSlateColor(Tracker.HasError()?Danger:(Face?Tracker.HasFace():Tracker.HasBody())?Mint:Tracker.Running()?Warn:Muted);
    });};
    auto TrackLabel=[&](bool Face){return Label(Text([this,Face]{
        const bool Found=Face?Tracker.HasFace():Tracker.HasBody();
        return FText::FromString(FString(Face?TEXT("● 面部 "):TEXT("● 身体 "))+
            (Tracker.HasError()?TEXT("异常"):Found?TEXT("追踪中"):Tracker.Running()?TEXT("等待"):TEXT("未启动")));
    }),10,StatusColor(Face));};

    const auto Preview=BuildPreview();
    if(Testing) TestLivePreview=Preview;
    return SNew(SStudioRoot).Studio(this)
    [
        SNew(SBorder).BorderImage(&Canvas).Padding(0)
        [
            SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight()
            [
                SNew(SBorder).BorderImage(&Chrome).Padding(FMargin(15,9))
                [
                    SNew(SHorizontalBox)
                    +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,15,0)
                    [Label(T(TEXT("VRM / LIVE")),15,FSlateColor(Mint),true)]
                    +SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0)
                    [
                        SNew(SComboButton).IsEnabled(Available).OnGetMenuContent_Lambda(SceneMenu)
                        .ButtonContent()
                        [
                            SNew(SBox).WidthOverride(132)
                            [
                                Label(Text([this]{
                                    const auto* Scene=Library.Find(Library.Selected);
                                    return FText::FromString((Scene?Scene->Name:FString(TEXT("工作场景")))+(IsDirty()?TEXT(" *"):TEXT("")));
                                }))
                            ]
                        ]
                    ]
                    +SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0)
                    [Button(T(TEXT("保存")),[this]{
                        if(!Library.Selected.IsValid())
                            OpenNameDialog(TEXT("保存场景"),FString(),[this](const FString& Name){return SaveScene(FGuid(),Name);});
                        else SaveScene(Library.Selected);
                    },false,Available)]
                    +SHorizontalBox::Slot().VAlign(VAlign_Center).Padding(10,0)
                    [
                        Label(Text([this]{return FText::FromString(SceneMessage);}),10,FSlateColor(Muted))
                    ]
                    +SHorizontalBox::Slot().AutoWidth()
                    [SNew(SButton).ButtonStyle(&ButtonStyle(false)).ContentPadding(FMargin(10,7)).IsFocusable(false)
                        .OnClicked_Lambda([this]{bCameraLocked=!bCameraLocked;return FReply::Handled();})
                        [SNew(SHorizontalBox)
                            +SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)
                            [SNew(SStudioIcon).Kind(EStudioIcon::Lock).Active(Active([this]{return bCameraLocked;}))]
                            +SHorizontalBox::Slot().VAlign(VAlign_Center)
                            [Label(Text([this]{return T(bCameraLocked?TEXT("镜头已锁定"):TEXT("镜头已解锁"));}))]]]
                ]
            ]
            +SVerticalBox::Slot().Padding(0,10,10,10)
            [
                SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,6,0)
                [SNew(SBox).WidthOverride(32)[Fold]]
                +SHorizontalBox::Slot()
                [
                    SNew(SVerticalBox)
                    +SVerticalBox::Slot()
                    [
                        SNew(SOverlay)
                        +SOverlay::Slot()
                        [
                            SNew(SBorder).BorderImage(&PreviewWell).Padding(4)
                            .ToolTipText(Text([this]{return FText::FromString(FString::Printf(TEXT("1920 × 1080 · %.0f FPS"),FPS));}))
                            [SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[Preview]]
                        ]
                        // The inspector covers the left edge without changing preview geometry.
                        +SOverlay::Slot().HAlign(HAlign_Left)
                        [
                            SNew(SBox).WidthOverride(382).Clipping(EWidgetClipping::ClipToBounds)
                            .Visibility_Lambda([this]{return bInspector?EVisibility::Visible:EVisibility::Collapsed;})
                            [
                                SNew(SBorder).BorderImage(&Card).Padding(10)
                                [
                                    SNew(SVerticalBox)
                                    +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[TabsRow]
                                    +SVerticalBox::Slot()[Inspector]
                                ]
                            ]
                        ]
                        // These bottom-aligned layers cover the preview without reserving a row.
                        +SOverlay::Slot().VAlign(VAlign_Bottom).Padding(8,0,8,8)
                        [BuildLiveDock()]
                        +SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0,0,8,8)
                        [BuildLiveDockHandle()]
                    ]
                    +SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)
                    [SNew(SScrollBox).Orientation(Orient_Horizontal)+SScrollBox::Slot()[Faces]]
                ]
            ]
            +SVerticalBox::Slot().AutoHeight()
            [
                SNew(SBorder).BorderImage(&Chrome).Padding(FMargin(15,6))
                [
                    SNew(SHorizontalBox)
                    +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,11,0)[TrackLabel(true)]
                    +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[TrackLabel(false)]
                    +SHorizontalBox::Slot().VAlign(VAlign_Center).Padding(11,0)
                    [
                        Label(Text([this]{
                            if(FPlatformTime::Seconds()<CalibrationUntil) return FText::FromString(CalibrationMessage);
                            if((!bInspector||ActiveTab!=0)&&!Message.IsEmpty()&&!bModelLoading) return FText::FromString(Message);
                            if((!bInspector||ActiveTab!=3)&&!BackgroundMessage.IsEmpty()) return FText::FromString(BackgroundMessage);
                            return Tracker.HasError()||Tracker.Status==TEXT("正在启动…")?FText::FromString(Tracker.Status):FText::GetEmpty();
                        }),10,FSlateColor(Muted))
                    ]
                    +SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)
                    [Button(T(TEXT("校准")),[this]{Calibrate();})]
                    +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,6,0)
                    [Label(Text([this]{return StreamStatusText();}),10,FSlateColor(Mint))]
                ]
            ]
        ]
    ];
}
