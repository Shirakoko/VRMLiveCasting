namespace
{
template<class F> TAttribute<FText> LiveText(F Fn){ return TAttribute<FText>::CreateLambda(MoveTemp(Fn)); }
const TCHAR* AudioKindLabel(EStudioAudioKind Kind)
{
    switch(Kind)
    {
        case EStudioAudioKind::Input: return TEXT("音频输入采集");
        case EStudioAudioKind::Application: return TEXT("应用程序音频采集");
        default: return TEXT("桌面音频");
    }
}
FText PlaybackConflictText(const FStudioLive* Live,const FStudioAudioSource& Source,bool bEnabled)
{
    if(!Live||!bEnabled||Source.Kind==EStudioAudioKind::Input) return FText::GetEmpty();
    TArray<FString> Names;
    for(const auto& S:Live->Sources())
    {
        if(S.Id==Source.Id||!S.bEnabled||S.Kind==EStudioAudioKind::Input||S.Kind==Source.Kind) continue;
        Names.Add(FString::Printf(TEXT("「%s」"),*(S.Name.IsEmpty()?FString(AudioKindLabel(S.Kind)):S.Name)));
    }
    return Names.IsEmpty()?FText::GetEmpty():
        FText::FromString(TEXT("启用后将关闭")+FString::Join(Names,TEXT("、"))+TEXT("，避免同一段声音采集两次。"));
}
TSharedRef<SButton> DockButton(const TCHAR* Title,TFunction<void()> Action,TAttribute<bool> Enabled=true)
{
    return SNew(SButton).ButtonStyle(&ButtonStyle(false))
        .ContentPadding(FMargin(7,3)).HAlign(HAlign_Center).IsEnabled(Enabled)
        .OnClicked_Lambda([Action]{Action();return FReply::Handled();})[Label(T(Title),10)];
}
class SStudioDockGrip final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SStudioDockGrip){}
        SLATE_ARGUMENT(TFunction<void(float)>, Resize)
    SLATE_END_ARGS()
    void Construct(const FArguments& A){ Resize=A._Resize; SetCursor(EMouseCursor::ResizeUpDown); }
    FVector2D ComputeDesiredSize(float) const override { return {8,6}; }
    FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E) override
    {
        return E.GetEffectingButton()==EKeys::LeftMouseButton?FReply::Handled().CaptureMouse(SharedThis(this)):FReply::Unhandled();
    }
    FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E) override
    {
        if(!HasMouseCapture()) return FReply::Unhandled();
        const auto Delta=G.AbsoluteToLocal(E.GetLastScreenSpacePosition())-G.AbsoluteToLocal(E.GetScreenSpacePosition());
        Resize(float(Delta.Y));
        return FReply::Handled();
    }
    FReply OnMouseButtonUp(const FGeometry&,const FPointerEvent& E) override
    {
        return HasMouseCapture()&&E.GetEffectingButton()==EKeys::LeftMouseButton?
            FReply::Handled().ReleaseMouseCapture():FReply::Unhandled();
    }
    int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,
        FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool) const override
    {
        const auto* White=FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
        FSlateDrawElement::MakeBox(Out,Layer,G.ToPaintGeometry(),White,ESlateDrawEffect::None,C(35,49,62));
        FSlateDrawElement::MakeBox(Out,Layer+1,G.ToPaintGeometry(FVector2f(44,2),
            FSlateLayoutTransform(FVector2f((G.GetLocalSize().X-44)/2,2))),White,ESlateDrawEffect::None,Muted);
        return Layer+1;
    }
private:
    TFunction<void(float)> Resize;
};
class SStudioStereoMeter final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SStudioStereoMeter){}
        SLATE_ARGUMENT(TFunction<FStudioAudioMeter()>, Read)
    SLATE_END_ARGS()
    void Construct(const FArguments& A){ Read=A._Read; }
    FVector2D ComputeDesiredSize(float) const override { return {100,10}; }
    int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,
        FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool) const override
    {
        const auto Meter=Read();
        const auto* White=FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
        const float Width=FMath::Max(0.f,float(G.GetLocalSize().X));
        const auto Ratio=[](float Value){return FMath::Clamp((60+20*FMath::LogX(10.f,FMath::Max(.001f,Value)))/60,0.f,1.f);};
        const auto Rect=[&](float X,float Y,float W,int32 Z,FLinearColor Color){
            if(W>0.f) FSlateDrawElement::MakeBox(Out,Layer+Z,G.ToPaintGeometry(FVector2f(W,4),
                FSlateLayoutTransform(FVector2f(X,Y))),White,ESlateDrawEffect::None,Color);
        };
        const float Level[]={Ratio(Meter.Left),Ratio(Meter.Right)};
        const float Held[]={Ratio(Meter.HoldLeft),Ratio(Meter.HoldRight)};
        for(int32 I=0;I<2;++I)
        {
            const float Y=I*6;
            const float N=Level[I];
            Rect(0,Y,Width,0,C(39,52,65));
            Rect(0,Y,Width*FMath::Min(N,.8f),1,C(73,205,134));
            Rect(.8f*Width,Y,Width*FMath::Max(0.f,FMath::Min(N,.95f)-.8f),1,Warn);
            Rect(.95f*Width,Y,Width*FMath::Max(0.f,N-.95f),1,Danger);
            if(Held[I]>.01f&&Width>=2) Rect(FMath::Min(Held[I]*Width,Width-2),Y,2,2,Held[I]>=.999f?Danger:Ink);
        }
        return Layer+2;
    }
private:
    TFunction<FStudioAudioMeter()> Read;
};
}

void AStudioMode::RefreshAudioRows()
{
    if(!Live||!AudioSourceRows||!AudioMixRows) return;
    AudioSourceRows->ClearChildren();
    AudioMixRows->ClearChildren();
    if(Live->Sources().IsEmpty())
    {
        AudioSourceRows->AddSlot().Padding(0,7)[Label(T(TEXT("点击 ＋ 添加声音")),10,FSlateColor(Muted))];
        AudioMixRows->AddSlot().Padding(0,7)[Label(T(TEXT("添加后可在开播前检查音量")),10,FSlateColor(Muted))];
    }
    for(const auto& Source:Live->Sources())
    {
        const FGuid Id=Source.Id;
        const auto Lookup=[this,Id]()->const FStudioAudioSource*{return Live?Live->Find(Id):nullptr;};
        AudioSourceRows->AddSlot().Padding(0,1)
        [
            SNew(SButton).ButtonStyle(&ButtonStyle(false)).ContentPadding(FMargin(6,3))
            .ToolTipText_Lambda([this,Id,Lookup]{
                const auto* S=Lookup();
                return S?FText::FromString(FString(AudioKindLabel(S->Kind))+TEXT(" · ")+S->Target.Label+
                    TEXT("\n")+Live->Meter(Id).Status):FText::GetEmpty();
            })
            .OnClicked_Lambda([this,Id]{SelectedAudio=Id; return FReply::Handled();})
            [Label(LiveText([Lookup]{const auto* S=Lookup();return S?FText::FromString(S->Name):FText::GetEmpty();}),10,
                TAttribute<FSlateColor>::CreateLambda([this,Id]{return FSlateColor(Id==SelectedAudio?Mint:Ink);})) ]
        ];
        const auto SetGain=[this,Id,Lookup](float Db,bool bOff){
            if(const auto* S=Lookup()) Live->SetMix(Id,Db,S->bMuted,bOff);
        };
        const auto ChangeMute=[this,Id,Lookup]{
            if(const auto* S=Lookup()) Live->SetMix(Id,S->GainDb,!S->bMuted,S->bOff);
        };
        auto Mute=SNew(SButton).ButtonStyle(&ButtonStyle(false)).ContentPadding(FMargin(4,2))
            .OnClicked_Lambda([ChangeMute]{ChangeMute();return FReply::Handled();})
            [Label(LiveText([Lookup]{const auto* S=Lookup(); return T(S&&S->bMuted?TEXT("已静音"):TEXT("静音"));}),9)];
        auto Db=SNew(SEditableTextBox).SelectAllTextWhenFocused(true)
            .Text_Lambda([Lookup]{
                const auto* S=Lookup();
                return !S||S->bOff?T(TEXT("-∞")):FText::FromString(FString::Printf(TEXT("%.1f"),S->GainDb));
            })
            .OnTextCommitted_Lambda([SetGain](const FText& Value,ETextCommit::Type Why){
                if(Why==ETextCommit::OnCleared) return;
                FString Raw=Value.ToString().TrimStartAndEnd();
                float Parsed;
                if(Raw==TEXT("-∞")||Raw.Equals(TEXT("-inf"),ESearchCase::IgnoreCase)) SetGain(-60,true);
                else if(FDefaultValueHelper::ParseFloat(Raw,Parsed)) SetGain(Parsed,false);
            });
        AudioMixRows->AddSlot().Padding(0,1,3,4)
        [
            SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight()
            [SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(.65f).VAlign(VAlign_Center).Padding(0,0,4,0)
                    [Label(LiveText([Lookup]{const auto* S=Lookup();return S?FText::FromString(S->Name):FText::GetEmpty();}),10)]
                +SHorizontalBox::Slot().FillWidth(.65f).VAlign(VAlign_Center)
                    [Label(LiveText([this,Id]{return Live?FText::FromString(Live->Meter(Id).Status):FText::GetEmpty();}),9,FSlateColor(Muted))]
                +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4,0)
                    [SNew(SBox).WidthOverride(50)[Db]]
                +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [Label(T(TEXT("dB")),9,FSlateColor(Muted))]
                +SHorizontalBox::Slot().AutoWidth().Padding(4,0,0,0)[Mute]]
            +SVerticalBox::Slot().AutoHeight().Padding(0,3,0,0)
            [SNew(SStudioStereoMeter).Read([this,Id]{return Live?Live->Meter(Id):FStudioAudioMeter();})]
            +SVerticalBox::Slot().AutoHeight()
            [SNew(SSlider).Value_Lambda([Lookup]{
                const auto* S=Lookup();return !S||S->bOff?0.f:.01f+.99f*(S->GainDb+60)/72;
            }).OnValueChanged_Lambda([SetGain](float Value){SetGain((Value-.01f)*72/.99f-60,Value<.005f);})
              .SliderBarColor(Muted).SliderHandleColor(Mint)]
        ];
    }
}

TSharedRef<SWidget> AStudioMode::BuildLiveDockHandle()
{
    auto Open=Button(T(TEXT("直播工作台")),[this]{bLiveDock=true;});
    Open->SetToolTipText(LiveText([this]{
        const auto Status=Live?Live->Status():FStudioLiveStatus();
        const FString& Error=Status.Error.IsEmpty()?LiveMessage:Status.Error;
        return Error.IsEmpty()?T(TEXT("展开音频混音器和推流控制")):FText::FromString(Error);
    }));
    if(Testing) TestOpenLiveDrawer=Open;
    return SNew(SHorizontalBox)
        .Visibility_Lambda([this]{return bLiveDock?EVisibility::Collapsed:EVisibility::Visible;})
        +SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0)
        [SNew(SButton).ButtonStyle(&ButtonStyle(false)).ContentPadding(FMargin(7,3))
            .Visibility_Lambda([this]{return Live&&Live->IsActive()?EVisibility::Visible:EVisibility::Collapsed;})
            .IsEnabled_Lambda([this]{return Live&&Live->Status().State!=EStudioLiveState::Stopping;})
            .OnClicked_Lambda([this]{ToggleStream();return FReply::Handled();})
            [Label(LiveText([this]{return T(Live&&Live->Status().State==EStudioLiveState::Stopping?
                TEXT("正在停止…"):TEXT("停止推流"));}),10)]]
        +SHorizontalBox::Slot().AutoWidth()[Open];
}

float AStudioMode::LiveDockHeightLimit() const
{
    const float Height=Panel?float(Panel->GetCachedGeometry().GetLocalSize().Y):0.f;
    return Height>0?FMath::Clamp(Height*.34f,120.f,390.f):390.f;
}

void AStudioMode::ResizeLiveDock(float Delta)
{
    const float Limit=LiveDockHeightLimit();
    LiveDockHeight=FMath::Clamp(FMath::Min(LiveDockHeight,Limit)+Delta,118.f,Limit);
}

TSharedRef<SWidget> AStudioMode::BuildLiveDock()
{
    SAssignNew(AudioSourceRows,SScrollBox);
    SAssignNew(AudioMixRows,SScrollBox);
    RefreshAudioRows();
    const auto CanEdit=TAttribute<bool>::CreateLambda([this]{return Live&&Live->Find(SelectedAudio);});
    auto SourcePanel=SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[Label(T(TEXT("音频来源")),11,FSlateColor(Ink),true)]
        +SVerticalBox::Slot()[AudioSourceRows.ToSharedRef()]
        +SVerticalBox::Slot().AutoHeight()
        [SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().Padding(0,0,4,0)
            [SNew(SComboButton).ButtonStyle(&ButtonStyle(false)).ContentPadding(FMargin(6,2))
                .IsEnabled_Lambda([this]{return Live&&Live->Sources().Num()<FStudioLive::MaxSources;})
                .ButtonContent()[Label(T(TEXT("＋")),11)]
                .OnGetMenuContent_Lambda([this]{
                    auto Menu=SNew(SVerticalBox);
                    auto Open=[this](EStudioAudioKind Kind){
                        FSlateApplication::Get().DismissAllMenus();
                        OpenAudioSource(uint8(Kind));
                    };
                    Menu->AddSlot().AutoHeight().Padding(3)
                        [DockButton(AudioKindLabel(EStudioAudioKind::Input),[Open]{Open(EStudioAudioKind::Input);})];
                    auto Playback=DockButton(TEXT("应用程序或桌面音频"),[this,Open]{
                        auto Kind=FStudioLive::SupportsApplications()?EStudioAudioKind::Application:EStudioAudioKind::Desktop;
                        if(Live) for(const auto& S:Live->Sources())
                            if(S.bEnabled&&S.Kind!=EStudioAudioKind::Input){ Kind=S.Kind; break; }
                        Open(Kind);
                    });
                    Playback->SetToolTipText(T(TEXT("在窗口里用下拉菜单二选一，不能同时开启。")));
                    Menu->AddSlot().AutoHeight().Padding(3)[Playback];
                    return Menu;
                })]
            +SHorizontalBox::Slot().AutoWidth().Padding(0,0,4,0)
            [DockButton(TEXT("－"),[this]{
                if(!Live||!Live->Find(SelectedAudio)) return;
                Live->Remove(SelectedAudio); SelectedAudio.Invalidate(); RefreshAudioRows();
            },CanEdit)]
            +SHorizontalBox::Slot().AutoWidth()
            [DockButton(TEXT("属性"),[this]{
                if(const auto* S=Live?Live->Find(SelectedAudio):nullptr) OpenAudioSource(uint8(S->Kind),SelectedAudio);
            },CanEdit)]];
    auto MixPanel=SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[Label(T(TEXT("音频混音器")),11,FSlateColor(Ink),true)]
        +SVerticalBox::Slot()[AudioMixRows.ToSharedRef()];
    const auto StreamLabel=LiveText([this]{
        if(!Live) return T(TEXT("开始推流"));
        switch(Live->Status().State)
        {
            case EStudioLiveState::Stopping: return T(TEXT("正在停止…"));
            case EStudioLiveState::Live:
            case EStudioLiveState::Connecting:
            case EStudioLiveState::Reconnecting: return T(TEXT("停止推流"));
            default: return T(TEXT("开始推流"));
        }
    });
    auto StartButton=SNew(SButton).ButtonStyle(&ButtonStyle(true)).ContentPadding(FMargin(8,3)).HAlign(HAlign_Center)
        .IsEnabled_Lambda([this]{return Live&&Live->Status().State!=EStudioLiveState::Stopping;})
        .OnClicked_Lambda([this]{ToggleStream();return FReply::Handled();})
        [Label(StreamLabel,11,FSlateColor(Dark),true)];
    auto ObsButton=SNew(SButton).ButtonStyle(&ButtonStyle(false)).ContentPadding(FMargin(7,3)).HAlign(HAlign_Center)
        .OnClicked_Lambda([this]{ToggleOutput();return FReply::Handled();})
        [Label(LiveText([this]{return T(Output.IsValid()?TEXT("关闭 OBS 输出"):TEXT("开启 OBS 输出"));}),10)];
    auto SettingsButton=DockButton(TEXT("推流设置"),[this]{OpenStreamSettings();},
        TAttribute<bool>::CreateLambda([this]{return Live&&!Live->IsActive();}));
    auto ControlPanel=SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[Label(T(TEXT("控制")),11,FSlateColor(Ink),true)]
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[StartButton]
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)[SettingsButton]
        +SVerticalBox::Slot().AutoHeight()[ObsButton];
    auto Close=DockButton(TEXT("收起直播工作台"),[this]{bLiveDock=false;});
    static const FSlateRoundedBoxBrush DrawerSurface(C(20,27,37),10);
    auto Drawer=SNew(SBorder).BorderImage(&DrawerSurface).Padding(FMargin(8,4))
        .Clipping(EWidgetClipping::ClipToBounds)
        .Visibility_Lambda([this]{return bLiveDock?EVisibility::Visible:EVisibility::Collapsed;})
        [SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight()
            [SNew(SStudioDockGrip).Resize([this](float Delta){ResizeLiveDock(Delta);})]
            +SVerticalBox::Slot().AutoHeight().Padding(0,4,0,4)
            [SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth().Padding(0,0,7,0)
                    [Close]
                +SHorizontalBox::Slot().VAlign(VAlign_Center)
                    [Label(LiveText([this]{
                        const auto S=Live?Live->Status():FStudioLiveStatus();
                        return FText::FromString(S.Error.IsEmpty()?LiveMessage:S.Error);
                    }),9,FSlateColor(Warn))]
            ]
            +SVerticalBox::Slot().AutoHeight()
            [SNew(SBox).HeightOverride_Lambda([this]{return FOptionalSize(FMath::Min(LiveDockHeight,LiveDockHeightLimit()));})
            [SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(.52f).Padding(0,0,5,0)
                    [SNew(SBorder).BorderImage(&Card).Padding(FMargin(8,5))[SourcePanel]]
                +SHorizontalBox::Slot().FillWidth(1.f).Padding(0,0,5,0)
                    [SNew(SBorder).BorderImage(&Card).Padding(FMargin(8,5))[MixPanel]]
                +SHorizontalBox::Slot().AutoWidth()
                    [SNew(SBorder).BorderImage(&Card).Padding(FMargin(8,5))[ControlPanel]]
            ]]
        ];
    if(Testing)
    {
        TestLiveDrawer=Drawer;
        TestCloseLiveDrawer=Close;
    }
    return Drawer;
}

void AStudioMode::OpenAudioSource(uint8 RawKind,FGuid Edit)
{
    if(!Live) return;
    if(auto Existing=LiveDialog.Pin()){ Existing->BringToFront(); return; }
    auto Source=MakeShared<FStudioAudioSource>();
    if(const auto* Existing=Live->Find(Edit)) *Source=*Existing;
    else
    {
        Source->Kind=EStudioAudioKind(RawKind);
        Source->Name=AudioKindLabel(Source->Kind);
        Source->bEnabled=true;
    }
    const bool bPlayback=Source->Kind!=EStudioAudioKind::Input;
    auto Picker=SNew(SWindow).Title(T(bPlayback?TEXT("应用程序或桌面音频"):AudioKindLabel(Source->Kind)))
        .ClientSize(FVector2D(510,bPlayback?372:275)).SupportsMaximize(false).SupportsMinimize(false);
    LiveDialog=Picker;
    Picker->SetOnWindowClosed(FOnWindowClosed::CreateWeakLambda(this,[this](const TSharedRef<SWindow>&){LiveDialog.Reset();}));
    const TWeakPtr<SWindow> Weak=Picker;
    auto Name=SNew(SEditableTextBox).Text(FText::FromString(Source->Name)).SelectAllTextWhenFocused(true);
    auto Error=Label(FText::GetEmpty(),10,FSlateColor(Warn));
    auto Enabled=SNew(SCheckBox).IsChecked(Source->bEnabled?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
        [Label(T(TEXT("启用采集（不会回放到扬声器）")),10)];
    auto Kept=MakeShared<TArray<FStudioAudioChoice>>();
    Kept->SetNum(3);
    (*Kept)[uint8(Source->Kind)]=Source->Target;
    auto ApplyKind=[Source,Kept,Name](EStudioAudioKind Kind){
        if(Source->Kind==Kind) return;
        (*Kept)[uint8(Source->Kind)]=Source->Target;
        const FString PreviousLabel=AudioKindLabel(Source->Kind);
        const FString PreviousTarget=Source->Target.Label.Left(80);
        Source->Kind=Kind;
        Source->Target=(*Kept)[uint8(Kind)];
        const FString Current=Name->GetText().ToString();
        if(Current==PreviousLabel||(!PreviousTarget.IsEmpty()&&Current==PreviousTarget))
            Name->SetText(FText::FromString(Source->Target.Label.IsEmpty()?AudioKindLabel(Kind):Source->Target.Label.Left(80)));
    };
    auto Mode=SNew(SComboButton)
        .ButtonContent()[Label(LiveText([Source]{return T(AudioKindLabel(Source->Kind));}),10)]
        .OnGetMenuContent_Lambda([Source,ApplyKind]{
            auto Menu=SNew(SVerticalBox);
            for(auto Kind:{EStudioAudioKind::Application,EStudioAudioKind::Desktop})
            {
                const bool bSupported=Kind!=EStudioAudioKind::Application||FStudioLive::SupportsApplications();
                const FString Title=FString(Source->Kind==Kind?TEXT("✓ "):TEXT(""))+AudioKindLabel(Kind);
                auto Item=DockButton(*Title,[ApplyKind,Kind]{
                    FSlateApplication::Get().DismissAllMenus();
                    ApplyKind(Kind);
                },bSupported);
                if(!bSupported) Item->SetToolTipText(T(TEXT("应用程序音频采集需要 Windows 11。")));
                Menu->AddSlot().AutoHeight().Padding(3)[Item];
            }
            return Menu;
        });
    auto Target=SNew(SComboButton)
        .ButtonContent()[Label(LiveText([Source]{return Source->Target.Label.IsEmpty()?T(TEXT("选择…")):FText::FromString(Source->Target.Label);}),10)]
        .OnGetMenuContent_Lambda([Source,Name]{
            auto List=SNew(SScrollBox);
            const auto Choices=FStudioLive::Choices(Source->Kind);
            for(const auto& Choice:Choices)
                List->AddSlot().Padding(3)[DockButton(*Choice.Label,[Source,Name,Choice]{
                    if(!Source->Id.IsValid()) Name->SetText(FText::FromString(Choice.Label.Left(80)));
                    Source->Target=Choice;
                    FSlateApplication::Get().DismissAllMenus();
                })];
            if(Choices.IsEmpty()) List->AddSlot().Padding(6)[Label(T(Source->Kind==EStudioAudioKind::Application?
                TEXT("未找到正在运行的应用，请打开后重试。"):TEXT("未找到可用设备，请连接后重试。")),10)];
            return SNew(SBox).MaxDesiredHeight(260)[List];
        });
    auto Hint=Label(LiveText([Source]{
        return T(Source->Kind==EStudioAudioKind::Desktop?
            TEXT("会包含该播放设备上的全部声音，包括系统通知。与应用程序音频只能开启一种。"):
            Source->Kind==EStudioAudioKind::Application?
            TEXT("只收所选应用及其子进程。重新启动应用后请重新选择。与桌面音频只能开启一种。"):
            TEXT("一旦启用，即可在混音器查看电平。"));
    }),9,FSlateColor(Muted));
    Hint->SetAutoWrapText(true);
    auto Conflict=Label(LiveText([this,Source,Enabled]{
        return PlaybackConflictText(Live.Get(),*Source,Enabled->IsChecked());
    }),10,FSlateColor(Warn));
    Conflict->SetAutoWrapText(true);
    Conflict->SetVisibility(TAttribute<EVisibility>::CreateLambda([this,Source,Enabled]{
        return PlaybackConflictText(Live.Get(),*Source,Enabled->IsChecked()).IsEmpty()?
            EVisibility::Collapsed:EVisibility::Visible;
    }));
    auto Body=SNew(SVerticalBox);
    if(bPlayback)
    {
        Body->AddSlot().AutoHeight().Padding(0,0,0,4)[Label(T(TEXT("采集方式")))];
        Body->AddSlot().AutoHeight().Padding(0,0,0,8)[Mode];
    }
    Body->AddSlot().AutoHeight().Padding(0,0,0,4)[Label(T(TEXT("来源名称")))];
    Body->AddSlot().AutoHeight().Padding(0,0,0,8)[Name];
    Body->AddSlot().AutoHeight().Padding(0,0,0,4)[Label(LiveText([Source]{
        return T(Source->Kind==EStudioAudioKind::Desktop?TEXT("播放设备"):
            Source->Kind==EStudioAudioKind::Application?TEXT("应用程序"):TEXT("输入设备"));
    }))];
    Body->AddSlot().AutoHeight().Padding(0,0,0,8)[Target];
    Body->AddSlot().AutoHeight().Padding(0,0,0,8)[Enabled];
    Body->AddSlot().AutoHeight()[Hint];
    Body->AddSlot().AutoHeight().Padding(0,6,0,0)[Conflict];
    Body->AddSlot().VAlign(VAlign_Center)[Error];
    Body->AddSlot().AutoHeight()
        [SNew(SHorizontalBox)
         +SHorizontalBox::Slot().HAlign(HAlign_Right).Padding(0,0,5,0)
            [DockButton(TEXT("取消"),[Weak]{if(auto W=Weak.Pin()) W->RequestDestroyWindow();})]
         +SHorizontalBox::Slot().AutoWidth()
            [Button(LiveText([this,Source,Enabled]{
                return PlaybackConflictText(Live.Get(),*Source,Enabled->IsChecked()).IsEmpty()?
                    T(TEXT("保存")):T(TEXT("保存并切换"));
            }),[this,Source,Name,Enabled,Error,Weak]{
                if(!Live) return;
                Source->Name=Name->GetText().ToString();
                Source->bEnabled=Enabled->IsChecked();
                FString Reason;
                const bool Replace=Source->bEnabled&&Live->Conflicts(Source->Kind,Source->Id);
                if(!Live->SetSource(*Source,Replace,Reason)){Error->SetText(FText::FromString(Reason));return;}
                SelectedAudio=Source->Id.IsValid()?Source->Id:Live->Sources().Last().Id;
                RefreshAudioRows();
                if(auto W=Weak.Pin()) W->RequestDestroyWindow();
            },true)]];
    Picker->SetContent(SNew(SBorder).BorderImage(&Card).Padding(14)[Body]);
    FSlateApplication::Get().AddWindow(Picker);
}

void AStudioMode::OpenStreamSettings()
{
    if(!Live||Live->IsActive()) return;
    if(auto Existing=LiveDialog.Pin()){ Existing->BringToFront(); return; }
    auto Window=SNew(SWindow).Title(T(TEXT("推流设置 · 自定义 RTMP / RTMPS"))).ClientSize(FVector2D(550,385))
        .SupportsMaximize(false).SupportsMinimize(false);
    LiveDialog=Window;
    Window->SetOnWindowClosed(FOnWindowClosed::CreateWeakLambda(this,[this](const TSharedRef<SWindow>&){LiveDialog.Reset();}));
    const TWeakPtr<SWindow> Weak=Window;
    auto Settings=MakeShared<FStudioStreamSettings>(Live->Settings());
    auto Server=SNew(SEditableTextBox).Text(FText::FromString(Settings->Server)).HintText(T(TEXT("rtmps://服务器/应用")));
    auto Key=SNew(SEditableTextBox).Text(FText::FromString(Settings->Key)).IsPassword(true);
    auto Remember=SNew(SCheckBox).IsChecked(Settings->bRemember?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
        [Label(T(TEXT("记住推流码（Windows 加密保存）")),10)];
    auto RateBox=SNew(SNumericEntryBox<int32>).Value_Lambda([Settings]{return TOptional<int32>(Settings->Kbps);})
        .MinValue(500).MaxValue(30000).AllowSpin(false)
        .OnValueCommitted_Lambda([Settings](int32 Value,ETextCommit::Type){Settings->Kbps=Value;});
    auto Error=Label(FText::GetEmpty(),10,FSlateColor(Warn));
    const auto Toggle=[Settings](bool bHeight,int32 Value,const TCHAR* Title){
        return Button(T(Title),[Settings,bHeight,Value]{(bHeight?Settings->Height:Settings->Fps)=Value;},false,true,
            TAttribute<bool>::CreateLambda([Settings,bHeight,Value]{return (bHeight?Settings->Height:Settings->Fps)==Value;}));
    };
    auto Body=SNew(SVerticalBox);
    const auto Add=[Body](TSharedRef<SWidget> W,float Pad=6){Body->AddSlot().AutoHeight().Padding(0,0,0,Pad)[W];};
    Add(Label(T(TEXT("服务器地址"))),3);
    Add(Server);
    Add(Label(T(TEXT("推流码"))),3);
    Add(Key);
    Add(Remember,9);
    Add(SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth().Padding(0,0,4,0)[Toggle(true,720,TEXT("720p"))]
        +SHorizontalBox::Slot().AutoWidth().Padding(0,0,14,0)[Toggle(true,1080,TEXT("1080p"))]
        +SHorizontalBox::Slot().AutoWidth().Padding(0,0,4,0)[Toggle(false,30,TEXT("30 FPS"))]
        +SHorizontalBox::Slot().AutoWidth()[Toggle(false,60,TEXT("60 FPS"))]);
    Add(SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)[Label(T(TEXT("视频码率 (kbps)")))]
        +SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(100)[RateBox]]);
    Add(Label(T(TEXT("H.264 自动编码  ·  AAC 160 kbps  ·  关键帧 2 秒")),10,FSlateColor(Muted)));
    Body->AddSlot().VAlign(VAlign_Center)[Error];
    Add(SNew(SHorizontalBox)
        +SHorizontalBox::Slot().HAlign(HAlign_Right).Padding(0,0,6,0)
            [DockButton(TEXT("取消"),[Weak]{if(auto W=Weak.Pin()) W->RequestDestroyWindow();})]
        +SHorizontalBox::Slot().AutoWidth()
            [Button(T(TEXT("保存")),[this,Weak,Settings,Server,Key,Remember,Error]{
                if(!Live) return;
                Settings->Server=Server->GetText().ToString();
                Settings->Key=Key->GetText().ToString();
                Settings->bRemember=Remember->IsChecked();
                FString Reason;
                if(!Live->SetSettings(*Settings,Reason)){Error->SetText(FText::FromString(Reason));return;}
                LiveMessage.Reset();
                if(auto W=Weak.Pin()) W->RequestDestroyWindow();
            },true)],0);
    Window->SetContent(SNew(SBorder).BorderImage(&Card).Padding(14)[Body]);
    FSlateApplication::Get().AddWindow(Window);
}

void AStudioMode::ToggleStream()
{
    if(!Live) return;
    if(Live->IsActive())
    {
        if(Live->Status().State!=EStudioLiveState::Stopping&&
           FMessageDialog::Open(EAppMsgType::YesNo,T(TEXT("要停止推流吗？")))==EAppReturnType::Yes) Live->Stop();
        return;
    }
    if(!Live->Start(LiveMessage)) { OpenStreamSettings(); return; }
    LiveMessage.Reset();
}
FText AStudioMode::StreamStatusText() const
{
    const auto S=Live?Live->Status():FStudioLiveStatus();
    const auto Sec=int32(S.Seconds);
    switch(S.State)
    {
        case EStudioLiveState::Connecting:return T(TEXT("正在连接推流服务器…"));
        case EStudioLiveState::Reconnecting:
            return FText::FromString(FString::Printf(TEXT("重连中 %d/10"),S.Retry));
        case EStudioLiveState::Stopping:return T(TEXT("正在停止…"));
        case EStudioLiveState::Failed:return T(TEXT("推流失败"));
        case EStudioLiveState::Live:
            return FText::FromString(FString::Printf(TEXT("直播中  %02d:%02d:%02d   %d kbps   丢帧 %d"),
                Sec/3600,(Sec/60)%60,Sec%60,S.Kbps,S.Dropped));
        default:return T(TEXT("未开播"));
    }
}
