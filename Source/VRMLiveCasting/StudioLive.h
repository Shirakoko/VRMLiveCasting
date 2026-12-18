#pragma once

#include "CoreMinimal.h"

class UTextureRenderTarget2D;

enum class EStudioAudioKind : uint8 { Input, Application, Desktop };
struct FStudioAudioChoice
{
    FString Selector, Label;
    uint32 Pid=0; // Session only; never restored from disk.
};
struct FStudioAudioSource
{
    FGuid Id;
    EStudioAudioKind Kind=EStudioAudioKind::Input;
    FStudioAudioChoice Target;
    FString Name;
    float GainDb=0;
    bool bMuted=false, bEnabled=false, bOff=false; // Off = the fader is at -infinity.
};
struct FStudioAudioMeter
{
    float Left=0, Right=0, HoldLeft=0, HoldRight=0;
    FString Status;
};
struct FStudioStreamSettings
{
    FString Server, Key;
    int32 Height=1080, Fps=30, Kbps=6000;
    bool bRemember=false;
    bool Validate(FString& Reason) const;
};
enum class EStudioLiveState : uint8 { Idle, Connecting, Live, Reconnecting, Stopping, Failed };
struct FStudioLiveStatus
{
    EStudioLiveState State=EStudioLiveState::Idle;
    double Seconds=0;
    int32 Kbps=0, Dropped=0, Retry=0;
    FString Encoder, Error;
};

class FStudioLive
{
public:
    explicit FStudioLive(bool bTest=false);
    ~FStudioLive();
    void Tick(UTextureRenderTarget2D* Target);
    static bool SupportsApplications();
    static TArray<FStudioAudioChoice> Choices(EStudioAudioKind Kind);
    const TArray<FStudioAudioSource>& Sources() const;
    const FStudioAudioSource* Find(FGuid Id) const;
    FStudioAudioMeter Meter(FGuid Id) const;
    bool Conflicts(EStudioAudioKind Kind, FGuid Except={}) const;
    bool SetSource(FStudioAudioSource Source, bool bReplaceConflicts, FString& Reason);
    void Remove(FGuid Id);
    void SetMix(FGuid Id,float Db,bool Muted,bool Off);
    const FStudioStreamSettings& Settings() const;
    bool SetSettings(FStudioStreamSettings Settings,FString& Reason);
    bool Start(FString& Reason);
    void Stop();
    FStudioLiveStatus Status() const;
    bool IsActive() const;
    static constexpr int32 MaxSources=12;
private:
    struct FImpl;
    TUniquePtr<FImpl> Impl;
};
