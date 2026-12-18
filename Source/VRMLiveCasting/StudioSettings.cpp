#include "StudioSettings.h"
#include "HAL/FileManager.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Windows/WindowsHWrapper.h"

static float Limit(float Value, float Min, float Max, float Default=0)
{
    return FMath::IsFinite(Value)?FMath::Clamp(Value,Min,Max):Default;
}

void FStudioFraming::Normalize()
{
    Zoom=Limit(Zoom,.15f,4,1);
    Height=Limit(Height,-1.5f,1.5f);
    Pan=Limit(Pan,-1.5f,1.5f);
    Yaw=Limit(Yaw,-180,180);
}

void FStudioLayer::Normalize()
{
    if(uint8(Fit)>uint8(EStudioFit::Stretch)) Fit=EStudioFit::Fill;
    Center.X=Limit(Center.X,-.5f,1.5f,.5f); Center.Y=Limit(Center.Y,-.5f,1.5f,.5f);
    Size.X=Limit(Size.X,.025f,4,1); Size.Y=Limit(Size.Y,.025f,4,1);
    Crop.X=Limit(Crop.X,0,.95f); Crop.Y=Limit(Crop.Y,0,.95f);
    Crop.Z=Limit(Crop.Z,0,.95f-Crop.X); Crop.W=Limit(Crop.W,0,.95f-Crop.Y);
    Opacity=Limit(Opacity,0,1,1);
}

bool StudioLayerQuad(const FStudioLayer& L,FIntPoint Source,FStudioLayerQuad& Out)
{
    if(Source.X<=0||Source.Y<=0) return false;
    const FVector2D U(L.Crop.X,L.Crop.Y), V(1-L.Crop.Z,1-L.Crop.W);
    FVector2D Size=L.Size;
    if(L.Fit!=EStudioFit::Stretch)
    {
        const double Ratio=(Source.X*(V.X-U.X))/(Source.Y*(V.Y-U.Y))/(16./9.);
        if((Ratio>=Size.X/Size.Y)==(L.Fit==EStudioFit::Fill)) Size.X=Size.Y*Ratio;
        else Size.Y=Size.X/Ratio;
    }
    const FVector2D A=L.Center-Size*.5,B=L.Center+Size*.5;
    FVector2D Min(0,0),Max(1,1);
    if(L.Fit==EStudioFit::Fill&&!L.bOverflowFill)
    {
        const FVector2D P=L.Center-L.Size*.5,Q=L.Center+L.Size*.5;
        Min=FVector2D(FMath::Max(P.X,0.),FMath::Max(P.Y,0.));
        Max=FVector2D(FMath::Min(Q.X,1.),FMath::Min(Q.Y,1.));
    }
    Out.Min=FVector2D(FMath::Max(Min.X,A.X),FMath::Max(Min.Y,A.Y));
    Out.Max=FVector2D(FMath::Min(Max.X,B.X),FMath::Min(Max.Y,B.Y));
    if(Out.Max.X<=Out.Min.X||Out.Max.Y<=Out.Min.Y) return false;
    Out.UVMin=U+(V-U)*(Out.Min-A)/Size;
    Out.UVMax=U+(V-U)*(Out.Max-A)/Size;
    return true;
}

void FStudioLook::Normalize()
{
    Color=FLinearColor(Limit(Color.R,0,1),Limit(Color.G,0,1,1),Limit(Color.B,0,1),1);
    Frame.Normalize();
    for(auto& Layer:Layers) Layer.Normalize();
    Light=Limit(Light,0,8,2.2f);
    LightColor=FLinearColor(Limit(LightColor.R,0,1,1),Limit(LightColor.G,0,1,1),Limit(LightColor.B,0,1,1),1);
}

FStudioLook FStudioLookV1::Upgrade() const
{
    FStudioLook Result;
    Result.Model=Model; Result.Color=Color; Result.Light=Light; Result.Frame=Frame;
    if(!Picture.Path.IsEmpty())
    {
        auto& Layer=Result.Layers.AddDefaulted_GetRef();
        Layer.Id=FGuid::NewGuid();
        Layer.Path=Picture.Path;
        Layer.Name=FPaths::GetCleanFilename(Picture.Path);
        Layer.Fit=Picture.Fit;
        Layer.bVisible=Background==EStudioBackground::Picture;
        Layer.bOverflowFill=true;
        Layer.Center=FVector2D(.5,.5)+Picture.Offset;
        Layer.Size=FVector2D(Limit(Picture.Scale,.25f,4,1));
    }
    Result.Normalize();
    return Result;
}

const FStudioScene* FStudioLibrary::Find(FGuid Id) const
{
    return Scenes.FindByPredicate([Id](const FStudioScene& Item){return Item.Id==Id;});
}

FString FStudioLibrary::ValidateName(const FString& Name,FGuid Except) const
{
    if(Name.IsEmpty()||Name.Len()>48) return TEXT("场景名称需为 1–48 个字符");
    for(const TCHAR C:Name) if(FChar::IsControl(C)) return TEXT("名称不能包含控制字符");
    for(const auto& Scene:Scenes)
        if(Scene.Id!=Except&&Scene.Name.Equals(Name,ESearchCase::IgnoreCase)) return TEXT("已有同名场景");
    return {};
}

FString FStudioLibrary::DefaultPath()
{
    return FPaths::ProjectSavedDir()/TEXT("Scenes/Studio.json");
}

bool FStudioLibrary::Read(const FString& Path)
{
    FString Json;
    FStudioLibrary Next;
    if(IFileManager::Get().FileSize(*Path)>4*1024*1024||!FFileHelper::LoadFileToString(Json,*Path)) return false;
    TSharedPtr<FJsonObject> Object;
    if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Object)||!Object) return false;
    int32 VersionOnDisk=1;
    Object->TryGetNumberField(TEXT("version"),VersionOnDisk)||Object->TryGetNumberField(TEXT("Version"),VersionOnDisk);
    if(VersionOnDisk==1)
    {
        FStudioLibraryV1 Old;
        if(!FJsonObjectConverter::JsonObjectToUStruct(Object.ToSharedRef(),&Old)||Old.Scenes.Num()>128) return false;
        Next.Selected=Old.Selected;
        Next.Working=Old.Working.Upgrade();
        for(const auto& Scene:Old.Scenes)
        {
            auto& Converted=Next.Scenes.AddDefaulted_GetRef();
            Converted.Id=Scene.Id; Converted.Name=Scene.Name; Converted.Look=Scene.Look.Upgrade();
        }
        // A working copy and its preset used to compare equal when unchanged.
        if(const auto* Preset=Next.Find(Next.Selected);
           Preset&&Preset->Look.Layers.Num()==1&&Next.Working.Layers.Num()==1)
            Next.Working.Layers[0].Id=Preset->Look.Layers[0].Id;
        Next.bNeedsV1Backup=true;
    }
    else if(VersionOnDisk!=2||!FJsonObjectConverter::JsonObjectToUStruct(Object.ToSharedRef(),&Next)) return false;
    if(Next.Scenes.Num()>128) return false;
    const auto CheckLayers=[](const FStudioLook& Look){
        if(Look.Layers.Num()>MaxLayers) return false;
        int32 LiveCaptures=0;
        TSet<FGuid> Ids, WindowSelections;
        for(const auto& Layer:Look.Layers)
        {
            if(!Layer.Id.IsValid()||Ids.Contains(Layer.Id)) return false;
            Ids.Add(Layer.Id);
            if(Layer.IsLiveCapture())
            {
                ++LiveCaptures;
                if(Layer.WindowSelection.IsValid())
                {
                    if(WindowSelections.Contains(Layer.WindowSelection)) return false;
                    WindowSelections.Add(Layer.WindowSelection);
                }
            }
            else if(Layer.Type!=EStudioLayerType::Picture||Layer.Path.IsEmpty()) return false;
        }
        return LiveCaptures<=MaxLiveCaptures;
    };
    if(!CheckLayers(Next.Working)) return false;
    TSet<FGuid> Ids;
    for(auto& Scene:Next.Scenes)
    {
        if(!Scene.Id.IsValid()||Ids.Contains(Scene.Id)||!Next.ValidateName(Scene.Name,Scene.Id).IsEmpty()
           ||!CheckLayers(Scene.Look)) return false;
        Ids.Add(Scene.Id);
        Scene.Look.Normalize();
    }
    if(!Ids.Contains(Next.Selected)) Next.Selected.Invalidate();
    Next.Working.Normalize();
    *this=MoveTemp(Next);
    return true;
}

bool FStudioLibrary::Write(const FString& Path) const
{
    FString Json;
    if(!FJsonObjectConverter::UStructToJsonObjectString(*this,Json)) return false;
    IFileManager& Files=IFileManager::Get();
    if(!Files.MakeDirectory(*FPaths::GetPath(Path),true)) return false;
    const FString Backup=Path+TEXT(".v1.bak");
    if(bNeedsV1Backup&&Files.FileExists(*Path)&&!Files.FileExists(*Backup)
       &&Files.Copy(*Backup,*Path,false)!=COPY_OK) return false;
    const FString Temp=Path+TEXT(".tmp");
    if(!FFileHelper::SaveStringToFile(Json,*Temp,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
    const FString NativeTemp=Files.ConvertToAbsolutePathForExternalAppForWrite(*Temp);
    const FString NativePath=Files.ConvertToAbsolutePathForExternalAppForWrite(*Path);
    // Replace without unlinking the working copy first.
    return ::MoveFileExW(*NativeTemp,*NativePath,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
}
