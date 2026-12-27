#include "view_math.h"
#include <iostream>
#include <stdexcept>
#include <string>
using namespace seated;
static void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
static void near(float actual,float expected,const char* message){require(std::isfinite(actual)&&std::abs(actual-expected)<0.0002f,message);}
static void same(Vec3 actual,Vec3 expected,const char* message){near(actual.x,expected.x,message);near(actual.y,expected.y,message);near(actual.z,expected.z,message);}
int main(){
    Camera body;body.origin={10,20,30};
    const auto initialBody=body;
    const Vec3 aim=body.origin+body.forward*1000;
    const float symmetric[]={-1,1,-1,1};
    const Orientation identity;
    const Vec3 leftOffset{-0.032f,0,0},rightOffset{0.032f,0,0};
    for(float yaw:{-75.f,-30.f,0.f,30.f,75.f})for(float pitch:{-40.f,0.f,40.f})for(float roll:{-30.f,0.f,30.f}){
        auto head=headOrientation(yaw,pitch,roll);
        auto eye=composeEye(body,head,{0.1f,0.05f,-0.1f},identity,leftOffset,48);
        same(body.origin,initialBody.origin,"Head movement changed the aim origin");
        same(body.forward,initialBody.forward,"Head movement changed the aim direction");
        same(aim,Vec3{1010,20,30},"Head movement changed the aim target");
        near(length(eye.forward),1,"View basis is not normalized");
        near(dot(eye.forward,eye.right),0,"View basis is not orthogonal");
        near(dot(eye.forward,eye.up),0,"View basis is not orthogonal");
        near(dot(eye.right,eye.up),0,"View basis is not orthogonal");
    }
    auto neutral=composeEye(body,identity,{},identity,{},48);
    auto rightLook=composeEye(body,headOrientation(30,0,0),{},identity,{},48);
    auto leftLook=composeEye(body,headOrientation(-30,0,0),{},identity,{},48);
    {
        // 960 pixels showing 640 units: arms at the widest spread, a zoom border, and a far tick.
        require(accuracyBracket(478.5f,346.5f,1.5f,13.5f,479.25f,479.25f,1.5f,9.f),"Accuracy arm must be recognised");
        require(accuracyBracket(586.5f,472.5f,1.5f,13.5f,479.25f,479.25f,1.5f,9.f),"Accuracy tick must be recognised");
        require(!accuracyBracket(400.f,479.f,160.f,1.5f,479.25f,479.25f,1.5f,9.f),"Long borders must stay on the HUD");
        require(!accuracyBracket(120.f,479.f,1.5f,13.5f,479.25f,479.25f,1.5f,9.f),"Distant ticks must stay on the HUD");
        const float uneven[]={-1.5f,.5f,-1.f,1.f};
        const auto moved=besideTarget({true,.2f,.1f,5.f},.1f,.1f,uneven);
        require(std::abs(moved.x-.3f)<.0001f&&std::abs(moved.y)<.0001f,"Brackets must keep their angular offset from the target");
    }
    auto centre=projectTarget(neutral,aim,symmetric);
    auto leftReticle=projectTarget(rightLook,aim,symmetric);
    auto rightReticle=projectTarget(leftLook,aim,symmetric);
    near(centre.x,0,"Neutral view must centre body aim");
    require(leftReticle.visible&&leftReticle.x< -0.5f,"Looking right must move fixed aim left");
    require(rightReticle.visible&&rightReticle.x>0.5f,"Looking left must move fixed aim right");
    auto upward=composeEye(body,headOrientation(0,25,0),{},identity,{},48);
    near(scopeZoom(75.f),1.f,"Normal view must not magnify");near(scopeZoom(0.f),1.f,"Invalid zoom must not magnify");
    require(scopeZoom(15.f)>5.8f&&scopeZoom(15.f)<5.9f,"Narrow scope view must magnify");
    require(steadyAim(100,100,.01f)==0&&steadyAim(65500,100,.05f)>0&&steadyAim(100,65500,.05f)<0,"Steady aim must take the short way round");
    require(std::abs(steadyAim(0,50,.011f))<10&&steadyAim(0,1820,.011f)>1000,"Steady aim must damp tremor but follow real movement");
    {int aim=0;for(int i=0;i<90;++i)aim+=steadyAim(aim,3000,.011f);require(std::abs(aim-3000)<=10,"Steady aim must settle on the hand direction");}
    require(projectTarget(upward,aim,symmetric).y<0,"Looking up must move fixed aim down");
    auto lean=composeEye(body,identity,{0.15f,0,0},identity,{},48);
    require(projectTarget(lean,aim,symmetric).x<0,"Leaning right must move fixed aim left");
    auto leftEye=composeEye(body,identity,{},identity,leftOffset,48);
    auto rightEye=composeEye(body,identity,{},identity,rightOffset,48);
    const auto close=body.origin+body.forward*100;
    require(projectTarget(leftEye,close,symmetric).x>0&&projectTarget(rightEye,close,symmetric).x<0,"Eyes must converge on a common close target");
    {
        bool armed=false;
        require(stickStep(armed,0,1)==0,"A stick already pushed must not step");
        require(stickStep(armed,0,0)==0&&stickStep(armed,0,.5f)==0&&stickStep(armed,0,1)==1,"Up must step once past the threshold");
        require(stickStep(armed,0,1)==0&&stickStep(armed,0,.5f)==0&&stickStep(armed,0,1)==0,"A held stick must step once");
        require(stickStep(armed,0,0)==0&&stickStep(armed,.1f,-.9f)==-1,"Down must step after returning to the middle");
        stickStep(armed,0,0);
        require(stickStep(armed,1,.3f)==0&&stickStep(armed,.7f,.7f)==0,"Sideways pushes must not step");
    }
    const float closeDisparity=projectTarget(leftEye,close,symmetric).x-projectTarget(rightEye,close,symmetric).x;
    const float farDisparity=projectTarget(leftEye,aim,symmetric).x-projectTarget(rightEye,aim,symmetric).x;
    require(closeDisparity>farDisparity*9,"Stereo convergence must depend on target depth");
    require(!projectTarget(neutral,body.origin-body.forward*100,symmetric).visible,"A target behind the head must not produce a front-facing reticle");
    require(!projectTarget(neutral,body.origin,symmetric).visible,"A zero-depth target must be rejected");
    auto behind=composeEye(body,headOrientation(160,0,0),{},identity,{},48);
    require(!projectTarget(behind,aim,symmetric).visible,"Looking away from body aim must hide the off-screen reticle");
    Camera turned=body;turned.forward={0,1,0};turned.right={-1,0,0};
    auto turnedEye=composeEye(turned,identity,{},identity,{},48);
    require(projectTarget(turnedEye,turned.origin+turned.forward*1000,symmetric).visible,"Turning body aim must carry a neutral view with it");
    near(projectTarget(turnedEye,turned.origin+turned.forward*1000,symmetric).x,0,"Body turn must remain independent of local head rotation");
    Anchor anchor;auto initial=headOrientation(35,0,0);anchor.recenter({},initial.back);
    Orientation recentered{anchor.direction(initial.right),anchor.direction(initial.up),anchor.direction(initial.back)};
    auto resetEye=composeEye(body,recentered,{},identity,{},48);
    near(projectTarget(resetEye,aim,symmetric).x,0,"Recenter must rebase the view without changing aim");
    const float asym[]={-1.25f,0.75f,-0.85f,1.15f};
    auto asymmetric=projectTarget(neutral,aim,asym);
    near(asymmetric.x,0.25f,"Body aim must respect asymmetric eye projection");
    Camera cameraEffect=body;
    const float tenDegrees=10.f*3.14159265358979323846f/180.f;
    cameraEffect.forward={std::cos(tenDegrees),std::sin(tenDegrees),0};
    cameraEffect.right={-std::sin(tenDegrees),std::cos(tenDegrees),0};
    cameraEffect.origin=cameraEffect.origin+Vec3{0,0,0.2f};
    auto shakenEye=composeEye(cameraEffect,identity,{},identity,{},48);
    require(projectTarget(shakenEye,aim,symmetric).x<0,"A camera-only rotation must not redirect the gameplay aim target");
    same(aim,Vec3{1010,20,30},"Camera effects changed the gameplay aim target");
    const auto panelCentre=hudPoint(body,.5f,.5f,96.f,115.2f,115.2f);
    auto cursor=intersectHud({0,0,0},{0,0,-1},2.f,2.4f,2.4f);
    require(cursor.hit,"Forward controller ray must intersect HUD");near(cursor.u,.5f,"Forward ray must centre menu cursor");near(cursor.v,.5f,"Forward ray must centre menu cursor vertically");
    cursor=intersectHud({.3f,0,0},{0,0,-1},2.f,2.4f,2.4f);require(cursor.hit&&cursor.u>.5f,"Controller translation must move the cursor");
    require(!intersectHud({0,0,0},{0,0,1},2.f,2.4f,2.4f).hit,"Backward controller ray must not move menu cursor");
    require(!intersectHud({0,0,0},{1,0,0},2.f,2.4f,2.4f).hit,"Parallel controller ray must not move menu cursor");
    for(float down:{-8.f,0.f,6.f,12.f})for(float u:{.15f,.5f,.85f})for(float v:{.15f,.5f,.85f}){
        const auto panel=hudTilt({(u-.5f)*2.4f,(.5f-v)*2.4f,-2.f},down);
        const Vec3 origins[]={{0,0,0},{.25f,-.25f,-.3f}};
        for(auto origin:origins){auto hit=intersectHud(origin,panel-origin,2.f,2.4f,2.4f,down);
            require(hit.hit,"Lowered HUD ray must hit rendered panel");near(hit.u,u,"Lowered HUD pointer horizontal mismatch");near(hit.v,v,"Lowered HUD pointer vertical mismatch");}
        const auto lp=hudEyePoint(identity,leftOffset,u,v,96.f,115.2f,115.2f,down);
        const auto rp=hudEyePoint(identity,rightOffset,u,v,96.f,115.2f,115.2f,down);
        near(lp.y,rp.y,"Lowered HUD introduced vertical stereo disparity");
    }
    const auto lowerCentre=hudEyePoint(identity,{},.5f,.5f,96.f,115.2f,115.2f,6.f);
    require(lowerCentre.y>0,"Positive down angle must lower HUD on screen");
    near(length(lowerCentre),96.f,"Lowering must preserve centre distance");
    auto preset=stepResolution(2400,true);require(preset.width==2844&&preset.height==2900,"Higher preset must retain native eye aspect");
    preset=stepResolution(2844,true);require(preset.width==3200&&preset.height==3200,"Largest preset must be available");
    preset=stepResolution(2844,false);require(preset.width==2400&&preset.height==2400,"2400 fallback must be one step below native");
    require(stepResolution(3200,true).width==3200&&stepResolution(960,false).width==960,"Preset stepping must stay within bounds");
    const auto directLeft=hudEyePoint(identity,leftOffset,.5f,.5f,96.f,115.2f,115.2f);
    same(directLeft,leftEye.viewPoint(panelCentre),"Direct HUD projection must match the exact neutral eye camera");
    for(float yaw:{-90.f,0.f,90.f})for(float pitch:{-45.f,0.f,45.f}){
        auto h=headOrientation(yaw,pitch,20.f);
        auto hc=composeEye(body,h,{.1f,.05f,0},identity,{},48.f);
        auto ec=composeEye(body,h,{.1f,.05f,0},identity,leftOffset,48.f);
        const auto actual=ec.viewPoint(hudPoint(hc,.6f,.4f,96.f,115.2f,115.2f));
        const auto expected=hudEyePoint(identity,leftOffset,.6f,.4f,96.f,115.2f,115.2f);
        require(length(actual-expected)<.001f,"HUD eye coordinates must be invariant to head motion");
    }
    same(panelCentre,body.origin+body.forward*96.f,"HUD centre must occupy a shared two-metre plane");
    const auto panelLeft=projectTarget(leftEye,panelCentre,symmetric),panelRight=projectTarget(rightEye,panelCentre,symmetric);
    require(panelLeft.x>0&&panelRight.x<0,"HUD eyes must converge onto the same panel point");
    near(panelLeft.y,panelRight.y,"Level HUD must not introduce vertical eye disparity");
    for(float yaw:{-120.f,0.f,70.f})for(float pitch:{-20.f,0.f,39.4f,60.f}){
        const auto h=headOrientation(yaw,pitch,0),lowered=headOrientation(yaw,pitch-39.4f,0);
        require(length(pointerBack(h.up,h.back,39.4f)-lowered.back)<.0001f,"Pointer pitch must lower the ray without changing heading");
        require(length(pointerBack(h.up,h.back,0)-h.back)<.0001f,"Zero pointer pitch must keep the raw controller ray");
    }
    const bool noGrip[]={false,false},rightGrip[]={false,true},leftGrip[]={true,false};
    int pointer=selectedPointer(-1,rightGrip,noGrip);require(pointer==1,"Right grip press must select right controller");
    pointer=selectedPointer(pointer,noGrip,rightGrip);require(pointer==1,"Releasing grip must keep the selected controller");
    pointer=selectedPointer(pointer,leftGrip,noGrip);require(pointer==0,"Left grip press must switch controller");
    pointer=selectedPointer(pointer,noGrip,leftGrip);require(pointer==0,"Left selection must persist without holding grip");
    auto movement=headRelativeMove(1,0,{0,1,0});near(movement.forward,0,"Head-right forward movement must not follow body forward");near(movement.right,1,"Head-right forward movement must follow head yaw");
    movement=headRelativeMove(0,1,{0,1,0});near(movement.forward,-1,"Strafing must rotate with head yaw");
    movement=headRelativeMove(1,0,{0,0,1});near(movement.forward,1,"Vertical gaze needs a stable movement fallback");
    auto stick=stickAxes(.1f,.1f);near(stick.forward,0,"Stick deadzone must prevent creep");
    stick=stickAxes(1,1);near(std::sqrt(stick.forward*stick.forward+stick.right*stick.right),1,"Diagonal stick must not exceed full scale");
    require(smoothTurn(.2f,.01f,180.f)==0&&smoothTurn(1.f,.01f,0.f)==0,"Turn deadzone and zero speed must not turn");
    for(float delta:{0.f,-1.f,-.011f,2.f})require(smoothTurn(1.f,delta,180.f)==0,"Invalid frame times must not turn");
    require(smoothTurn(.5f,.01f,180.f)==82&&smoothTurn(-.5f,.01f,180.f)==-82,"Half deflection must turn at quarter speed in both directions");
    for(int hz:{72,90,120}){int total=0;for(int i=0;i<hz;++i)total+=smoothTurn(1.f,1.f/hz,180.f);
        require(std::abs(total-32768)<=hz,"Turn speed must not depend on frame rate");}
    {
        TapHold press;
        require(tapHold(press,true,true,1000)==0&&tapHold(press,true,true,1300)==0&&tapHold(press,false,true,1320)==1&&tapHold(press,false,true,1340)==0,"A quick press must tap once on release");
        require(tapHold(press,true,true,2000)==0&&tapHold(press,true,true,2350)==2&&tapHold(press,true,true,9000)==0&&tapHold(press,false,true,9010)==0,"A hold must act once and not tap on release");
        require(tapHold(press,true,true,10000)==0&&(press.held=true)&&tapHold(press,true,true,10350)==0&&tapHold(press,false,true,10400)==0,"A press used for something else must not tap or hold");
        require(tapHold(press,true,true,20000)==0&&tapHold(press,true,false,20100)==0&&tapHold(press,true,true,20500)==0&&tapHold(press,false,true,20600)==0,"An interrupted press must do nothing");
        bool armed=false;stickStep(armed,0,0,.85f,.35f);
        require(stickStep(armed,.2f,.8f,.85f,.35f)==0&&stickStep(armed,.2f,.9f,.85f,.35f)==1,"The push setting must decide how far is enough");
        stickStep(armed,0,0,.85f,.35f);
        require(stickStep(armed,.9f,.1f,.85f,.35f)==0&&stickStep(armed,.6f,.8f,.85f,.35f)==0&&stickStep(armed,.1f,.95f,.85f,.35f)==0&&stickStep(armed,.3f,.1f,.85f,.35f)==0&&stickStep(armed,0,1,.85f,.35f)==0,"A push that began as a turn must not step");
        stickStep(armed,.1f,.1f,.85f,.35f);require(stickStep(armed,0,-1,.85f,.35f)==-1,"Recentering must allow the next step");
        require(questControls(-1,"oculus_touch"),"Quest Touch must get the Quest behavior");
        require(!questControls(-1,"playstation_vr2_sense")&&!questControls(-1,"knuckles")&&!questControls(-1,"")&&!questControls(-1,nullptr),"Other controllers must keep the standard behavior");
        require(!questControls(0,"oculus_touch")&&questControls(1,"playstation_vr2_sense"),"The setting must override the controller type");
        unsigned tap=0;
        require(!doubleTap(tap,5000)&&doubleTap(tap,5200),"Two quick touches must be a double tap");
        require(!doubleTap(tap,5300)&&!doubleTap(tap,5900),"Third and slow touches must not be a double tap");
        require(doubleTap(tap,6300)&&!doubleTap(tap,9000),"Double tap must reset after it fires");
        tap=0xFFFFFFF0u;require(doubleTap(tap,100),"Double tap must survive clock wraparound");
    }
    std::cout<<"Passed: 135 head poses, fixed body aim, reticle response, depth convergence, behind-head rejection, body turns, recenter, asymmetric projection, camera effects, shared HUD plane, head-relative movement, stick deadzone and smooth turning.\n";
}
