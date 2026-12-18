#pragma once

#include "CoreMinimal.h"

class UTexture2D;

struct FStudioWindowChoice
{
    UPTRINT Handle=0;
    uint32 Pid=0;
    FString Title;
    FString App;
    TArray<uint8> IconBGRA;
    bool bDisplay=false;
    FText Label() const { return FText::FromString(App.IsEmpty()?Title:Title+TEXT("  ·  ")+App); }
};

// The game thread owns selections and sessions. Windows/COM types stay out of Slate and UHT.
class FStudioWindowCapture
{
public:
    FStudioWindowCapture();
    ~FStudioWindowCapture();
    static TArray<FStudioWindowChoice> Choices(bool bIcons=false);
    static TArray<FStudioWindowChoice> Displays();
    bool Select(FGuid Key,const FStudioWindowChoice& Choice,FString& Error);
    void BeginFrame();
    UTexture2D* Frame(FGuid Key,bool bDisplay,bool bCursor,FString& Status,bool& bChanged);
    void EndFrame(TFunctionRef<bool(FGuid)> KeepInactive);
private:
    struct FImpl;
    TUniquePtr<FImpl> Impl;
};
