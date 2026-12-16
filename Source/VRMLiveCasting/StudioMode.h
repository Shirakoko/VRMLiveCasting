#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Tracking.h"
#include "Styling/SlateBrush.h"
#include "StudioMode.generated.h"

UCLASS()
class AStudioMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    AStudioMode();
    virtual void BeginPlay() override;
    virtual void Tick(float Dt) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    UPROPERTY() TObjectPtr<class UVrmAssetListObject> Avatar;
    UPROPERTY() TObjectPtr<class USkeletalMeshComponent> Mesh;
    UPROPERTY() TObjectPtr<class USceneCaptureComponent2D> Capture;
    UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> Backdrop;
    UPROPERTY() TObjectPtr<class UDirectionalLightComponent> Key;
    UPROPERTY() TObjectPtr<class UTextureRenderTarget2D> Screen;
    FSlateBrush Image;
    TSharedPtr<class SWidget> Panel;
    TWeakPtr<class SWindow> Output;
    FStudioOptions Opt;
    FTracking Tracker;
    FString Message;
    float HeadZ=145, Size=160, FPS=60;
    TMap<FName,TArray<TPair<FName,float>>> Mapping;
    void LoadAvatar(const FString& Path);
    void UpdateAvatar();
    void ToggleOutput();
    TSharedRef<SWidget> BuildUI();
    void SelectFile(bool Video);
    void CustomColor();
    void Diagnostics(float Dt);
    float TestTime=0;
    bool Testing=false;
};
