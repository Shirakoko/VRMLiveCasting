#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Tracking.h"
#include "StudioSettings.h"
#include "Layout/SlateRect.h"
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
    UPROPERTY() TObjectPtr<class UDirectionalLightComponent> KeyLight;
    UPROPERTY() TObjectPtr<class UTextureRenderTarget2D> Screen;
    UPROPERTY() TObjectPtr<class UTextureRenderTarget2D> BackdropTarget;
    UPROPERTY() TMap<FString,TObjectPtr<class UTexture2D>> Pictures;
    FSlateBrush Image;
    TSharedPtr<class SWidget> Panel;
    TWeakPtr<class SWindow> Output;
    TWeakPtr<class SWindow> WindowPicker;
    TWeakPtr<class SWindow> LiveDialog;
    TSharedPtr<class FStudioLive> Live;
    TSharedPtr<class SScrollBox> AudioSourceRows,AudioMixRows;
    FGuid SelectedAudio;
    bool bLiveDock=false;
    float LiveDockHeight=164;
    FString LiveMessage;
    FStudioOptions Opt;
    FStudioLibrary Library;
    FStudioLook Look;
    FTracking Tracker;
    FString Message;
    FString BackgroundMessage, SceneMessage, CalibrationMessage, PendingName;
    FString WorkingPath;
    TSharedPtr<class FStudioWindowCapture> WindowCapture;
    TSet<FString> PendingPictures;
    TMap<FString,FString> PictureErrors;
    TMap<FGuid,FString> WindowStatus;
    TMap<FGuid,FIntPoint> SourceSizes;
    FGuid SelectedLayer;
    TArray<FStudioLayer> CompositedLayers;
    FLinearColor CompositedColor;
    bool bCompositeDirty=true;
    FQuat AvatarBasis=FQuat::Identity;
    FBox AvatarBounds=FBox(ForceInit);
    FVector Shoulder=FVector::ZeroVector;
    bool bModelLoading=false, bSceneLoading=false, bClosing=false;
    bool bAdjustBackground=false, bInspector=true, bDropActive=false, bLibraryWritable=true;
    bool bTrackingDetails=false, bCameraLocked=true;
    int32 ActiveTab=0;
    double WorkingSaveAt=0, CalibrationUntil=0;
    float HeadZ=145, Size=160, FPS=60;
    TMap<FName,TArray<TPair<FName,float>>> Mapping;
    bool LoadAvatar(const FString& Path);
    void RequestAvatar(const FString& Path);
    void ClearAvatar();
    void UpdateAvatar();
    void ToggleOutput();
    TSharedRef<SWidget> BuildLiveDock();
    TSharedRef<SWidget> BuildLiveDockHandle();
    float LiveDockHeightLimit() const;
    void ResizeLiveDock(float Delta);
    void RefreshAudioRows();
    void OpenAudioSource(uint8 Kind,FGuid Edit={});
    void OpenStreamSettings();
    void ToggleStream();
    FText StreamStatusText() const;
    void TestStreamOutput();
    bool bStreamTest=false,bStreamTestSawLive=false;
    int32 StreamTestStage=0;
    double StreamTestStart=0;
    FGuid StreamAudioA,StreamAudioB;
    bool bStreamTestMixed=false;
    TSharedRef<SWidget> BuildUI();
    TSharedRef<SWidget> BuildPreview();
    enum class EFile { Avatar, Video, Picture };
    void SelectFile(EFile Kind,FGuid Replace={});
    void CustomColor(bool bLight=false);
    void ApplyColor(FLinearColor Color);
    void ApplyBackdrop();
    void RequestPicture(const FString& Path,FGuid Replace={});
    void DecodePicture(const FString& Path);
    void ChooseCapture(bool bDisplay,FGuid Replace={});
    bool BindWindow(const struct FStudioWindowChoice& Choice,FGuid Replace={});
    FString LayerStatus(const FStudioLayer& Layer) const;
    FStudioLayer* FindLayer(FGuid Id);
    FStudioLayer* ActiveLayer(){ return FindLayer(SelectedLayer); }
    void SelectLayer(FGuid Id);
    void RemoveLayer(FGuid Id);
    void MoveLayer(FGuid Id,int32 Index);
    void EditLayer(FGuid Id,TFunctionRef<void(FStudioLayer&)> Edit);
    void ApplyLayout(int32 Index);
    TSharedRef<class SWidget> BuildLayersUI();
    void RestoreWorkspace(const FString& ModelOverride);
    void SwitchScene(FGuid Id);
    void CompleteScene(FGuid Id,FStudioLook Next);
    bool SaveScene(FGuid Id,const FString& NewName=FString());
    bool RemoveScene(FGuid Id);
    bool RenameScene(FGuid Id,const FString& Name);
    bool IsDirty() const;
    bool SaveLibrary(FStudioLibrary Next);
    void ScheduleSave();
    void SaveWorkspace();
    bool Busy() const { return bModelLoading||bSceneLoading; }
    bool CanEditCamera() const { return !bCameraLocked&&Avatar&&!Busy(); }
    void ResetPreview();
    void ApplyPreset(int32 Index);
    void Calibrate();
    void HandleDrop(const TArray<FString>& Files);
    FReply HandleHotkey(const FKeyEvent& Event);
    void OpenNameDialog(const FString& Title,const FString& Initial,TFunction<bool(const FString&)> Accept);
    void ConfirmSceneSwitch(FGuid Id);
    void Diagnostics(float Dt);
    int32 TestStep=0;
    double TestAfter=0;
    TWeakPtr<SWidget> TestLivePreview,TestLiveDrawer;
    TWeakPtr<class SButton> TestOpenLiveDrawer,TestCloseLiveDrawer;
    FSlateRect TestExpandedPreviewBounds,TestExpandedDrawerBounds;
    FString TestFolder, TestDetails;
    FString TestWindowToken;
    bool bTestDisplayCapture=false;
    FGuid TestDisplayLayer;
    UPTRINT TestNativeA=0,TestNativeB=0;
    FGuid TestLayerA,TestLayerB,TestWindowsScene;
    FIntPoint TestOldWindowSize;
    float TestDeadline=0;
    int32 TestStressSeconds=0,TestStressFrames=0,TestStressSamples=0,TestStressMisses=0;
    double TestStressStart=0,TestStressNextSample=0,TestStressMinFPS=FLT_MAX;
    uint64 TestStressBaseMemory=0,TestStressPeakMemory=0;
    bool bTestOK=true;
    FGuid TestScene, TestBrokenModel, TestBrokenPicture;
    void TestWorkspace();
    void TestWindowWorkspace();
    void FinishSmoke();
    friend class SStudioPreview;
    friend class SStudioRoot;
    friend class SStudioLayerOrder;
    float TestTime=0;
    bool Testing=false;
};
