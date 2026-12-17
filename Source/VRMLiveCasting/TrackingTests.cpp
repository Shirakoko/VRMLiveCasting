#include "Tracking.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStudioFaceTest,"VRMLiveCasting.Tracking.Face",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStudioFaceTest::RunTest(const FString& Parameters)
{
    FTracking Tracker;
    FStudioOptions Opt;
    auto Frame=MakeShared<FJsonObject>();
    auto Weights=MakeShared<FJsonObject>();
    Frame->SetStringField(TEXT("state"),TEXT("frame"));
    TArray<TSharedPtr<FJsonValue>> Head;
    for(int i=0;i<9;++i) Head.Add(MakeShared<FJsonValueNumber>(i%4==0?1.:0.));
    Frame->SetArrayField(TEXT("head"),Head);
    Frame->SetObjectField(TEXT("blend"),Weights);
    auto Feed=[&](float Left,float Right,float Jaw){
        Weights->SetNumberField(TEXT("eyeBlinkLeft"),Left);
        Weights->SetNumberField(TEXT("eyeBlinkRight"),Right);
        Weights->SetNumberField(TEXT("jawOpen"),Jaw);
        Tracker.Consume(Frame,Opt,FPlatformTime::Seconds());
        Tracker.Tick(1.f/60,Opt);
    };
    const auto& Target=Tracker.Target.Shapes;
    const auto& Pose=Tracker.Pose.Shapes;
    auto Mouth=[](const TMap<FName,float>& S){
        return S.FindRef("aa")+S.FindRef("ih")+S.FindRef("ee")+S.FindRef("ou")+S.FindRef("oh");
    };

    Feed(.22f,.22f,0);
    TestEqual(TEXT("Below threshold"),Target.FindRef("blinkLeft"),0.f);
    Feed(.85f,.22f,0);
    const float Closed=Pose.FindRef("blinkLeft");
    TestTrue(TEXT("Fast single-eye closure"),Closed>.7f && Pose.FindRef("blinkRight")==0);
    Feed(.22f,.22f,0);
    TestTrue(TEXT("Independent hysteresis"),Target.FindRef("blinkLeft")>0 && Target.FindRef("blinkRight")==0);
    TestTrue(TEXT("Slower release"),Pose.FindRef("blinkLeft")>Closed*.5f && Pose.FindRef("blinkLeft")<Closed);
    Opt.Mirror=true;
    Feed(.22f,.22f,0);
    TestTrue(TEXT("Mirror moves active eye"),Target.FindRef("blinkRight")>0 && Target.FindRef("blinkLeft")==0);
    Feed(.1f,.1f,0);
    TestEqual(TEXT("Release below low threshold"),Target.FindRef("blinkRight"),0.f);
    Opt.Blink=.5f;
    Feed(.4f,.4f,0);
    TestEqual(TEXT("Custom threshold"),Target.FindRef("blinkLeft"),0.f);
    Feed(1,1,0);
    TestTrue(TEXT("Full blink"),Target.FindRef("blinkLeft")==1 && Target.FindRef("blinkRight")==1);

    Weights->SetNumberField(TEXT("mouthSmileLeft"),.8);
    Weights->SetNumberField(TEXT("mouthSmileRight"),.8);
    Weights->SetNumberField(TEXT("mouthPucker"),.8);
    Feed(0,0,.03f);
    TestEqual(TEXT("Closed lips suppress residual vowels"),Mouth(Target),0.f);
    const float Smile=Target.FindRef("happy");
    Feed(0,0,.6f);
    TestTrue(TEXT("Rounded vowel dominates"),Target.FindRef("ou")>.6f && Mouth(Pose)>.35f);
    TestTrue(TEXT("Speaking softens automatic smile"),Smile>Target.FindRef("happy") && Target.FindRef("happy")>0);
    Weights->SetNumberField(TEXT("mouthFunnel"),1);
    Weights->SetNumberField(TEXT("mouthStretchLeft"),1);
    Weights->SetNumberField(TEXT("mouthStretchRight"),1);
    Feed(0,0,1);
    TestEqual(TEXT("Mixed vowels share one budget"),Mouth(Target),1.f,1.e-6f);
    TestTrue(TEXT("Transition stays within budget"),Mouth(Pose)<=1.f+1.e-6f);
    Opt.Mouth=.5f;
    Feed(0,0,1);
    TestEqual(TEXT("Mouth gain"),Mouth(Target),.5f,1.e-6f);
    Tracker.Expression="happy";
    for(int i=0;i<10;++i) Feed(0,0,0);
    TestTrue(TEXT("Pause closes mouth"),Mouth(Pose)<.001f);
    TestTrue(TEXT("Manual expression retained"),Pose.FindRef("happy")>.9f);
    Feed(1,1,0);
    Tracker.Stop();
    Feed(.48f,.48f,0);
    TestEqual(TEXT("Stop clears blink latch"),Target.FindRef("blinkLeft"),0.f);
    return true;
}
#endif
