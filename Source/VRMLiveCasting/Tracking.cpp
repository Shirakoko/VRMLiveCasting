#include "Tracking.h"
#include "Common/UdpSocketBuilder.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

void FStudioOptions::Settings(bool Save)
{
    const TCHAR* Section = TEXT("LiveCasting");
    const FString Ini = GGameUserSettingsIni;
#define PREF(T,K) if(Save) GConfig->Set##T(Section,TEXT(#K),K,Ini); else GConfig->Get##T(Section,TEXT(#K),K,Ini);
    if(Save) GConfig->SetString(Section,TEXT("File"),*File,Ini);
    else GConfig->GetString(Section,TEXT("File"),File,Ini);
    PREF(Int,Camera)
    PREF(Bool,Mirror)
    PREF(Float,Gain)
    PREF(Float,Smooth)
    PREF(Float,Blink)
    PREF(Float,Mouth)
    PREF(Float,Zoom)
    PREF(Float,Height)
    PREF(Float,Light)
    FString Tint=Color.ToString();
    if(Save) GConfig->SetString(Section,TEXT("Tint"),*Tint,Ini);
    else GConfig->GetString(Section,TEXT("Tint"),Tint,Ini);
#undef PREF
    if(Save) GConfig->Flush(false,Ini);
    else Color.InitFromString(Tint);
}

void FTracking::Stop()
{
    bError=false;
    if(Running())
    {
        if(FPlatformProcess::IsProcRunning(Process)) FPlatformProcess::TerminateProc(Process);
        FPlatformProcess::CloseProc(Process);
        Process.Reset();
    }
    if(Socket) ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
    Socket=nullptr;
    Status=TEXT("已停止");
    LastFace=LastBody=LastSample=0;
    Seq=0;
    Filters.Reset();
    Target=FStudioPose();
    Neutral=FRotator::ZeroRotator;
    Blinking[0]=Blinking[1]=false;
}

void FTracking::Start(const FString& Source, int32 Camera)
{
    Stop();
    FString Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Tracker/LiveTracker/LiveTracker.exe"));
#if WITH_EDITOR
    Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Tracker/dist/LiveTracker/LiveTracker.exe"));
#endif
    Socket=FUdpSocketBuilder(TEXT("LiveCapture")).AsNonBlocking().BoundToAddress(FIPv4Address::InternalLoopback).BoundToPort(0);
    if(!Socket){ Status=TEXT("本地通信初始化失败"); bError=true; return; }
    FString Args=FString::Printf(TEXT("--port %d --parent %u --camera %d"),Socket->GetPortNo(),FPlatformProcess::GetCurrentProcessId(),Camera);
    if(Source==TEXT("demo")) Args+=TEXT(" --demo");
    else if(!Source.IsEmpty()) Args+=FString::Printf(TEXT(" --video \"%s\""),*Source);
    Process=FPlatformProcess::CreateProc(*Path,*Args,false,true,true,nullptr,0,nullptr,nullptr);
    if(!Running()){ Stop(); Status=TEXT("未找到动捕程序"); bError=true; return; }
    LastPacket=FPlatformTime::Seconds();
    Status=TEXT("正在启动…");
}

double FTracking::FFilter::Apply(double Raw,double Dt,float Smooth)
{
    if(!Ready){ Ready=true; Last=Value=Raw; }
    auto Alpha=[Dt](double Hz){ return 1.0/(1+1/(2*PI*Hz*Dt)); };
    Velocity+=Alpha(1.5)*((Raw-Last)/Dt-Velocity);
    Last=Raw;
    const double Cutoff=1.1+14*FMath::Square(1-Smooth)+.075*FMath::Abs(Velocity);
    Value+=Alpha(Cutoff)*(Raw-Value);
    return Value;
}

bool FTracking::Calibrate()
{
    if(HasFace()){ Neutral=RawHead; Filters.Reset(); return true; }
    return false;
}

void FTracking::Consume(const TSharedPtr<FJsonObject>& P,const FStudioOptions& O,double Now)
{
    FString State;
    if(!P->TryGetStringField(TEXT("state"),State)) return;
    LastPacket=Now;
    if(State!=TEXT("frame"))
    {
        if(State==TEXT("init")||State==TEXT("opening")) return;
        Stop();
        bError=true;
        Status=State==TEXT("camera")?TEXT("摄像头不可用，请检查占用和权限"):
            State==TEXT("lost")?TEXT("设备断开，请重新启动"):
            State==TEXT("video")?TEXT("无法读取视频"):TEXT("动捕模型初始化失败");
        return;
    }
    double Dt=FMath::Clamp(Now-LastSample,.008,.12);
    LastSample=Now;
    auto Filter=[&](FName Key,double Value){return Filters.FindOrAdd(Key).Apply(Value,Dt,O.Smooth);};
    const double Flip=O.Mirror?-1.:1.;
    const TArray<TSharedPtr<FJsonValue>> *H=nullptr,*B=nullptr;
    const TSharedPtr<FJsonObject>* Weights=nullptr;
    if(P->TryGetArrayField(TEXT("head"),H)&&H->Num()==9&&P->TryGetObjectField(TEXT("blend"),Weights))
    {
        auto M=[H](int I){return (*H)[I]->AsNumber();};
        RawHead=FRotator(-FMath::Atan2(M(7),M(8)),-FMath::Asin(M(6)),FMath::Atan2(M(3),M(0)))*(180./PI);
        FRotator R=(RawHead-Neutral).GetNormalized()*O.Gain;
        Target.Head=FRotator(Filter("p",FMath::Clamp(R.Pitch,-45.,45.)),
            Filter("y",Flip*FMath::Clamp(R.Yaw,-70.,70.)), Filter("r",Flip*FMath::Clamp(R.Roll,-40.,40.)));
        if(Now-LastFace>=.28) Blinking[0]=Blinking[1]=false;
        LastFace=Now;
        auto W=[&](FString Name)->float{
            if(O.Mirror)
            {
                if(Name.RemoveFromEnd(TEXT("Left"))) Name+=TEXT("Right");
                else if(Name.RemoveFromEnd(TEXT("Right"))) Name+=TEXT("Left");
            }
            double Value=0;
            (*Weights)->TryGetNumberField(Name,Value);
            return FMath::Clamp(Value,0.,1.);
        };
        auto& S=Target.Shapes;
        auto Blink=[&](int Eye,float V){
            // W mirrors the input; keep hysteresis attached to the physical eye.
            bool& Active=Blinking[O.Mirror?1-Eye:Eye];
            const float Release=FMath::Max(0.f,O.Blink-.065f);
            Active=V>(Active?Release:O.Blink);
            return Active?FMath::SmoothStep(Release,O.Blink+.38f,V):0.f;
        };
        S.Add("blinkLeft",Blink(0,W("eyeBlinkLeft")));
        S.Add("blinkRight",Blink(1,W("eyeBlinkRight")));

        // All vowels share one opening budget, including pursed and stretched lips.
        constexpr float JawRest=.035f;
        const float Jaw=FMath::Clamp((W("jawOpen")-JawRest)*O.Mouth/(1.f-JawRest),0.f,1.f);
        const float Round=W("mouthPucker"), Funnel=W("mouthFunnel");
        const float Wide=(W("mouthStretchLeft")+W("mouthStretchRight"))*.5f;
        const float Open=1.f-FMath::Max3(Round,Funnel,Wide);
        const float Scale=Jaw/(Open*Open+Round*Round+Funnel*Funnel+Wide*Wide);
        const float E=FMath::SmoothStep(.15f,.65f,Jaw);
        S.Add("aa",Open*Open*Scale);
        S.Add("ou",Round*Round*Scale);
        S.Add("oh",Funnel*Funnel*Scale);
        S.Add("ih",Wide*Wide*Scale*(1.f-E));
        S.Add("ee",Wide*Wide*Scale*E);
        S.Add("happy",.38f*(W("mouthSmileLeft")+W("mouthSmileRight"))*(1.f-.65f*Jaw));
        S.Add("surprised",W("browInnerUp")*(W("eyeWideLeft")+W("eyeWideRight"))*.5f);
        Target.Eyes=FRotator(9*(W("eyeLookUpLeft")+W("eyeLookUpRight")-W("eyeLookDownLeft")-W("eyeLookDownRight")),
            12*(W("eyeLookOutRight")+W("eyeLookInLeft")-W("eyeLookOutLeft")-W("eyeLookInRight")),0);
    }

    if(P->TryGetArrayField(TEXT("body"),B)&&B->Num()==8)
    {
        FVector V[8]; bool Good[8];
        for(int i=0;i<8;++i)
        {
            const TArray<TSharedPtr<FJsonValue>>* Row=nullptr;
            if(!(*B)[O.Mirror?(i^1):i]->TryGetArray(Row)||Row->Num()!=4) return;
            V[i]=FVector(-(*Row)[2]->AsNumber(),-Flip*(*Row)[0]->AsNumber(),-(*Row)[1]->AsNumber());
            Good[i]=(*Row)[3]->AsNumber()>.48;
        }
        if(Good[0]&&Good[1])
        {
            LastBody=Now;
            FVector Across=(V[1]-V[0]).GetSafeNormal();
            FVector Spine=(V[0]+V[1]-V[6]-V[7]).GetSafeNormal();
            double Lean=Good[6]&&Good[7]?-Spine.X*48:Target.Head.Pitch*.18;
            Target.Torso=FRotator(Filter("lean",FMath::Clamp(Lean,-22.,22.)),
                Filter("turn",FMath::Clamp(-Across.X*58,-40.,40.)),Filter("tilt",FMath::Clamp(-Across.Z*58,-28.,28.)));
            FStudioPose Rest;
            for(int i=0;i<2;++i)
            {
                Target.Arm[i]=Good[i+2]?(V[i+2]-V[i]).GetSafeNormal():Rest.Arm[i];
                Target.Forearm[i]=Good[i+2]&&Good[i+4]?(V[i+4]-V[i+2]).GetSafeNormal():Rest.Forearm[i];
            }
        }
    }
    Status=Now-LastFace<.25?(Now-LastBody<.25?TEXT("面部 + 半身"):TEXT("面部追踪")):
        (Now-LastBody<.25?TEXT("仅半身"):TEXT("等待人物入镜"));
}

void FTracking::Tick(float Dt,const FStudioOptions& Opt)
{
    double Now=FPlatformTime::Seconds();
    if(Socket)
    {
        TSharedPtr<FJsonObject> Newest;
        uint8 Bytes[8192]; int32 N;
        for(int i=0;i<64&&Socket->Recv(Bytes,sizeof(Bytes),N)&&N>0;++i)
        {
            FUTF8ToTCHAR Text((const ANSICHAR*)Bytes,N);
            TSharedPtr<FJsonObject> P;
            int64 Version=0,Number=0;
            if(FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Text.Length(),Text.Get())),P)
                &&P&&P->TryGetNumberField(TEXT("v"),Version)&&Version==1&&P->TryGetNumberField(TEXT("seq"),Number)&&Number>Seq)
            {
                Seq=Number; Newest=P;
            }
        }
        if(Newest) Consume(Newest,Opt,Now);
        if(Running()&&(!FPlatformProcess::IsProcRunning(Process)||Now-LastPacket>15))
        {
            Stop(); Status=TEXT("动捕无响应，请重试"); bError=true;
        }
    }
    FStudioPose Rest;
    bool Face=Now-LastFace<.28, Body=Now-LastBody<.32;
    const float Rate=22-12*Opt.Smooth;
    Pose.Head=FMath::RInterpTo(Pose.Head,Face?Target.Head:Rest.Head,Dt,Face?27:5);
    Pose.Eyes=FMath::RInterpTo(Pose.Eyes,Face?Target.Eyes:Rest.Eyes,Dt,Rate);
    Pose.Torso=FMath::RInterpTo(Pose.Torso,Body?Target.Torso:Rest.Torso,Dt,Body?Rate:5);
    for(int i=0;i<2;i++)
    {
        Pose.Arm[i]=FMath::VInterpTo(Pose.Arm[i],Body?Target.Arm[i]:Rest.Arm[i],Dt,Body?Rate:5);
        Pose.Forearm[i]=FMath::VInterpTo(Pose.Forearm[i],Body?Target.Forearm[i]:Rest.Forearm[i],Dt,Body?Rate:5);
    }
    for(auto& Pair:Target.Shapes) Pose.Shapes.FindOrAdd(Pair.Key);
    if(!Expression.IsNone()) Pose.Shapes.FindOrAdd(Expression);
    for(auto& Pair:Pose.Shapes)
    {
        float Value=Pair.Key==Expression?1.f:(Face?Target.Shapes.FindRef(Pair.Key):0.f);
        if(Pair.Key=="blinkLeft"||Pair.Key=="blinkRight")
        {
            const float Speed=Value>Pair.Value?80.f:28.f;
            Pair.Value=FMath::Lerp(Pair.Value,Value,1.f-FMath::Exp(-Speed*Dt));
        }
        else if(Pair.Key=="aa"||Pair.Key=="ou"||Pair.Key=="oh"||Pair.Key=="ih"||Pair.Key=="ee")
        {
            // Same response on all vowels preserves the budget during transitions.
            Pair.Value=FMath::Lerp(Pair.Value,Value,1.f-FMath::Exp(-52.f*Dt));
        }
        else Pair.Value=FMath::FInterpTo(Pair.Value,Value,Dt,Pair.Key==Expression?14:32);
    }
}
