#pragma once

#include "StudioLive.h"
#include "Async/Future.h"
#include "HAL/CriticalSection.h"
#include <atomic>

namespace StudioLiveInternal
{
constexpr int32 Rate=48000, Samples=1024, Channels=2, VideoWidth=1920, VideoHeight=1080;
using FAtomicStop=std::atomic<bool>;

struct FAudioBlock
{
    int64 Number=0;
    float Data[Samples*Channels]{};
};
struct FVideoFrame
{
    double At=0;
    TArray<uint8> Pixels;
};
// The capture, encoder and UI never hold a mutex during device or network I/O.
struct FMediaBus
{
    FCriticalSection Lock;
    TArray<FAudioBlock> Audio;
    TArray<TSharedPtr<const FVideoFrame,ESPMode::ThreadSafe>> Video;
    std::atomic<bool> bStreaming{false};
    std::atomic<int32> Dropped{0};
};
struct FAudioDevice;
class FAudioMixer
{
public:
    explicit FAudioMixer(TSharedRef<FMediaBus,ESPMode::ThreadSafe> Bus);
    ~FAudioMixer();
    void Apply(const FStudioAudioSource& Source, bool Restart);
    void Remove(FGuid Id);
    FStudioAudioMeter Meter(FGuid Id) const;
private:
    mutable FCriticalSection Lock;
    TMap<FGuid,TSharedPtr<FAudioDevice,ESPMode::ThreadSafe>> Devices;
    TArray<TSharedPtr<FAudioDevice,ESPMode::ThreadSafe>> Retired;
    TSharedRef<FMediaBus,ESPMode::ThreadSafe> Bus;
    TFuture<void> Mixer;
    FAtomicStop Quit{false};
    void Run();
};
bool SameApplicationTree(uint32 A,uint32 B);
bool ProtectKey(const FString& Key,FString& Encrypted);
FString UnprotectKey(const FString& Encrypted);

class FStream
{
public:
    explicit FStream(TSharedRef<FMediaBus,ESPMode::ThreadSafe> Bus): Bus(Bus) {}
    ~FStream();
    bool Start(const FStudioStreamSettings& Settings,FString& Reason);
    void Stop();
    FStudioLiveStatus Status() const;
private:
    TSharedRef<FMediaBus,ESPMode::ThreadSafe> Bus;
    TFuture<void> Worker;
    FAtomicStop Quit{false};
    mutable FCriticalSection Lock;
    FStudioLiveStatus State;
    void Run(FStudioStreamSettings Settings);
};
}
