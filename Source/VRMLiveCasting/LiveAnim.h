#pragma once
#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Tracking.h"
#include "LiveAnim.generated.h"

UCLASS(Transient)
class ULiveAnim : public UAnimInstance
{
    GENERATED_BODY()
public:
    UPROPERTY(Transient) TObjectPtr<class UVrmMetaObject> Meta;
    FStudioPose Input;
    FQuat Basis=FQuat::Identity;
    TMap<FName,int32> Bones;
    virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};
