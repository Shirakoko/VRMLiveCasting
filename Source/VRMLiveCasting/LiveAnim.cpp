#include "LiveAnim.h"
#include "Animation/AnimInstanceProxy.h"
#include "AnimNode_VrmSpringBone.h"
#include "VrmMetaObject.h"

namespace
{
struct FLiveProxy final : FAnimInstanceProxy
{
    explicit FLiveProxy(UAnimInstance* Instance):FAnimInstanceProxy(Instance){}
    FStudioPose Input;
    FQuat Basis;
    TMap<FName,int32> Bones;
    FAnimNode_VrmSpringBone Spring;

    virtual void PreUpdate(UAnimInstance* Instance,float Dt) override
    {
        FAnimInstanceProxy::PreUpdate(Instance,Dt);
        auto* Live=CastChecked<ULiveAnim>(Instance);
        Input=Live->Input;
        Basis=Live->Basis;
        Bones=Live->Bones;
        Spring.VrmMetaObject=Live->Meta;
    }

    virtual bool Evaluate(FPoseContext& Output) override
    {
        auto& Pose=Output.Pose;
        Pose.ResetToRefPose();
        if(!Spring.VrmMetaObject||Bones.IsEmpty()) return true;
        const FBoneContainer& Container=Pose.GetBoneContainer();
        auto Bone=[&](FName Name)
        {
            auto* Id=Bones.Find(Name);
            return Id?Container.MakeCompactPoseIndex(FMeshPoseBoneIndex(*Id)):FCompactPoseBoneIndex(INDEX_NONE);
        };
        // Read parent chains after each edit: do not cache child transforms across a parent rotation.
        auto CS=[&](FCompactPoseBoneIndex Id)
        {
            FTransform X=Pose[Id];
            for(auto Parent=Pose.GetParentBoneIndex(Id);Parent.IsValid();Parent=Pose.GetParentBoneIndex(Parent))
                X*=Pose[Parent];
            return X;
        };
        auto Delta=[&](FCompactPoseBoneIndex Id,FQuat Q)
        {
            if(!Id.IsValid()) return;
            auto Parent=Pose.GetParentBoneIndex(Id);
            FQuat P=Parent.IsValid()?CS(Parent).GetRotation():FQuat::Identity;
            Pose[Id].SetRotation((P.Inverse()*Q*P*Pose[Id].GetRotation()).GetNormalized());
        };
        auto Turn=[&](FName Id,FRotator R){
            Delta(Bone(Id),Basis*R.Quaternion()*Basis.Inverse());
        };
        bool Chest=Bone("chest").IsValid();
        Turn("spine",Input.Torso*(Chest?.45:1.));
        Turn("chest",Input.Torso*.55);
        FRotator Relative=Input.Head-Input.Torso;
        Turn("neck",Relative*.35);
        Turn("head",Relative*(Bone("neck").IsValid()?.65:1.));
        Turn("leftEye",Input.Eyes);
        Turn("rightEye",Input.Eyes);

        for(int i=0;i<2;++i)
        {
            auto Upper=Bone(i?"rightUpperArm":"leftUpperArm");
            auto Lower=Bone(i?"rightLowerArm":"leftLowerArm");
            auto Hand=Bone(i?"rightHand":"leftHand");
            if(!Upper.IsValid()||!Lower.IsValid()||!Hand.IsValid()) continue;
            FVector A=Input.Arm[i].GetSafeNormal(), B=Input.Forearm[i].GetSafeNormal();
            if(A.IsNearlyZero()||B.IsNearlyZero()) continue;
            const double Side=i?1.:-1.;
            Turn(i?"rightShoulder":"leftShoulder",FRotator(0,0,-Side*12*FMath::Max(0.,A.Z+.35)));
            // Scale elbow and wrist targets by the avatar's bind lengths; solve in the observed bend plane.
            const FVector Origin=CS(Upper).GetLocation(), Joint=CS(Lower).GetLocation();
            const double L1=(Joint-Origin).Size(), L2=(CS(Hand).GetLocation()-Joint).Size();
            if(FMath::Min(L1,L2)<.01) continue;
            const FVector Target=A*L1+B*L2;
            const FVector Axis=Target.GetSafeNormal();
            if(Axis.IsNearlyZero()) continue;
            double CosElbow=FMath::Clamp(A.Dot(B),-.91,.999);
            double Distance=FMath::Sqrt(L1*L1+L2*L2+2*L1*L2*CosElbow);
            double Along=(L1*L1-L2*L2+Distance*Distance)/(2*Distance);
            FVector Pole=(A-Axis*Axis.Dot(A)).GetSafeNormal();
            FVector Elbow=Axis*Along+Pole*FMath::Sqrt(FMath::Max(0.,L1*L1-Along*Along));
            Delta(Upper,FQuat::FindBetweenNormals((Joint-Origin).GetSafeNormal(),Basis.RotateVector(Elbow.GetSafeNormal())));
            FVector Forearm=CS(Hand).GetLocation()-CS(Lower).GetLocation();
            Delta(Lower,FQuat::FindBetweenNormals(Forearm.GetSafeNormal(),Basis.RotateVector((Axis*Distance-Elbow).GetSafeNormal())));
        }
        Spring.VrmMetaObject_Internal=FSoftObjectPath(Spring.VrmMetaObject);
        Spring.bCallByAnimInstance=true;
        Spring.CurrentDeltaTime=FMath::Clamp(GetDeltaSeconds(),.001f,.05f);
        if(!Spring.IsSpringInit())
        {
            Spring.Initialize_AnyThread_local(FAnimationInitializeContext(this));
            Spring.ComponentPose.SetLinkNode(&Spring);
        }
        FComponentSpacePoseContext Component(this);
        Component.Pose.InitPose(Pose);
        Spring.EvaluateComponentSpace_AnyThread(Component);
        FCSPose<FCompactPose>::ConvertComponentPosesToLocalPosesSafe(Component.Pose,Pose);
        return true;
    }
};
}

FAnimInstanceProxy* ULiveAnim::CreateAnimInstanceProxy(){return new FLiveProxy(this);}
