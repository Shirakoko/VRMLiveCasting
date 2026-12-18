#pragma once

#include "CoreMinimal.h"
#include "StudioSettings.generated.h"

UENUM()
enum class EStudioBackground : uint8 { Solid, Picture };
UENUM()
enum class EStudioFit : uint8 { Fill, Fit, Stretch };
UENUM()
enum class EStudioLayerType : uint8 { Picture, Window, Display };

USTRUCT()
struct FStudioLayer
{
    GENERATED_BODY()
    UPROPERTY() FGuid Id;
    UPROPERTY() EStudioLayerType Type=EStudioLayerType::Picture;
    UPROPERTY() FString Name;
    UPROPERTY() FString Path;
    UPROPERTY() FString WindowLabel;
    UPROPERTY() FGuid WindowSelection; // Unique selection key, never a native handle.
    UPROPERTY() bool bVisible=true;
    UPROPERTY() bool bLocked=false;
    UPROPERTY() bool bCursor=false;
    UPROPERTY() bool bOverflowFill=false; // Preserve the unclipped Fill geometry of version 1 pictures.
    UPROPERTY() FVector2D Center=FVector2D(.5,.5);
    UPROPERTY() FVector2D Size=FVector2D(1,1);
    UPROPERTY() FVector4 Crop=FVector4(0,0,0,0); // left, top, right, bottom
    UPROPERTY() float Opacity=1;
    UPROPERTY() EStudioFit Fit=EStudioFit::Fit;
    bool IsLiveCapture() const { return Type==EStudioLayerType::Window||Type==EStudioLayerType::Display; }
    void Normalize();
    bool operator==(const FStudioLayer& Other) const = default;
};

struct FStudioLayerQuad
{
    FVector2D Min,Max,UVMin,UVMax;
};
bool StudioLayerQuad(const FStudioLayer& Layer,FIntPoint Source,FStudioLayerQuad& Out);

USTRUCT()
struct FStudioFraming
{
    GENERATED_BODY()
    UPROPERTY() float Zoom=1;
    UPROPERTY() float Height=0;
    UPROPERTY() float Pan=0;
    UPROPERTY() float Yaw=0;
    void Normalize();
    bool operator==(const FStudioFraming& Other) const = default;
};

USTRUCT()
struct FStudioPicture
{
    GENERATED_BODY()
    UPROPERTY() FString Path;
    UPROPERTY() EStudioFit Fit=EStudioFit::Fill;
    UPROPERTY() FVector2D Offset=FVector2D::ZeroVector;
    UPROPERTY() float Scale=1;
};

USTRUCT()
struct FStudioLook
{
    GENERATED_BODY()
    UPROPERTY() FString Model;
    UPROPERTY() FLinearColor Color=FLinearColor::Green;
    UPROPERTY() TArray<FStudioLayer> Layers; // Bottom to top; independent of the VRM camera.
    UPROPERTY() FStudioFraming Frame;
    UPROPERTY() float Light=2.2f;
    UPROPERTY() FLinearColor LightColor=FLinearColor::White;
    void Normalize();
    bool operator==(const FStudioLook& Other) const = default;
};

USTRUCT()
struct FStudioLookV1
{
    GENERATED_BODY()
    UPROPERTY() FString Model;
    UPROPERTY() EStudioBackground Background=EStudioBackground::Solid;
    UPROPERTY() FLinearColor Color=FLinearColor::Green;
    UPROPERTY() FStudioPicture Picture;
    UPROPERTY() FStudioFraming Frame;
    UPROPERTY() float Light=2.2f;
    FStudioLook Upgrade() const;
};

USTRUCT()
struct FStudioSceneV1
{
    GENERATED_BODY()
    UPROPERTY() FGuid Id;
    UPROPERTY() FString Name;
    UPROPERTY() FStudioLookV1 Look;
};

USTRUCT()
struct FStudioLibraryV1
{
    GENERATED_BODY()
    UPROPERTY() int32 Version=1;
    UPROPERTY() TArray<FStudioSceneV1> Scenes;
    UPROPERTY() FGuid Selected;
    UPROPERTY() FStudioLookV1 Working;
};

USTRUCT()
struct FStudioScene
{
    GENERATED_BODY()
    UPROPERTY() FGuid Id;
    UPROPERTY() FString Name;
    UPROPERTY() FStudioLook Look;
};

USTRUCT()
struct FStudioLibrary
{
    GENERATED_BODY()
    static constexpr int32 MaxLayers=8,MaxLiveCaptures=5;
    UPROPERTY() int32 Version=2;
    UPROPERTY() TArray<FStudioScene> Scenes;
    UPROPERTY() FGuid Selected;
    UPROPERTY() FStudioLook Working;
    bool bNeedsV1Backup=false;

    const FStudioScene* Find(FGuid Id) const;
    FString ValidateName(const FString& Name, FGuid Except={}) const;
    bool Read(const FString& Path);
    bool Write(const FString& Path) const;
    static FString DefaultPath();
};
