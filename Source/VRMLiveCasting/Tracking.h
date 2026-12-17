#pragma once
#include "CoreMinimal.h"

struct FStudioOptions
{
    FString File;
    int32 Camera = 0;
    bool Mirror = false;
    float Gain = 1, Smooth = .45f, Blink = .24f, Mouth = 1.25f;
    float Zoom = 1, Height = 0, Light = 2.2f;
    FLinearColor Color = FLinearColor::Green;
    void Settings(bool Save);
};

struct FStudioPose
{
    FRotator Head = FRotator::ZeroRotator, Torso = FRotator::ZeroRotator, Eyes = FRotator::ZeroRotator;
    FVector Arm[2] = {{0,-.38,-.92},{0,.38,-.92}};
    FVector Forearm[2] = {{.32,-.26,-.91},{.32,.26,-.91}};
    TMap<FName,float> Shapes;
};

struct FTracking
{
    FStudioPose Pose;
    FString Status = TEXT("未启动");
    FName Expression;
    bool Running() const { return Process.IsValid(); }
    void Start(const FString& Source, int32 Camera);
    void Stop();
    void Tick(float Dt, const FStudioOptions& Opt);
    bool Calibrate();
    bool HasFace() const { return LastFace>0 && FPlatformTime::Seconds()-LastFace<.28; }
    bool HasBody() const { return LastBody>0 && FPlatformTime::Seconds()-LastBody<.32; }
    bool HasError() const { return bError; }
private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FStudioFaceTest;
#endif
    bool bError=false;
    bool Blinking[2]={};
    struct FFilter
    {
        double Last=0, Value=0, Velocity=0;
        bool Ready=false;
        double Apply(double Raw, double Dt, float Smooth);
    };
    FProcHandle Process;
    class FSocket* Socket = nullptr;
    TMap<FName,FFilter> Filters;
    double LastPacket=0, LastFace=0, LastBody=0, LastSample=0;
    int64 Seq=0;
    FStudioPose Target;
    FRotator Neutral=FRotator::ZeroRotator, RawHead=FRotator::ZeroRotator;
    void Consume(const TSharedPtr<class FJsonObject>& Packet, const FStudioOptions& Opt, double Now);
};
