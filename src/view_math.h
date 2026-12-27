#pragma once
#include <string_view>
#include <algorithm>
#include "tracking_math.h"

namespace seated {
inline Vec3 operator*(Vec3 v,float scale){return {v.x*scale,v.y*scale,v.z*scale};}
inline float dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline float length(Vec3 v){return std::sqrt(dot(v,v));}
struct Orientation {
    Vec3 right{1,0,0},up{0,1,0},back{0,0,1};
    Vec3 rotate(Vec3 v)const{return right*v.x+up*v.y+back*v.z;}
};
// Diagnostic convention: positive yaw looks right, positive pitch looks up,
// positive roll tilts the head clockwise. Values are in degrees.
inline Orientation headOrientation(float yaw,float pitch,float roll){
    constexpr float rad=3.14159265358979323846f/180.f;
    const float y=-yaw*rad,p=pitch*rad,r=-roll*rad;
    auto transform=[&](Vec3 v){
        v={std::cos(r)*v.x-std::sin(r)*v.y,std::sin(r)*v.x+std::cos(r)*v.y,v.z};
        v={v.x,std::cos(p)*v.y-std::sin(p)*v.z,std::sin(p)*v.y+std::cos(p)*v.z};
        return yawRotate(v,y);
    };
    return {transform({1,0,0}),transform({0,1,0}),transform({0,0,1})};
}
// Pitch a controller's local back axis so the pointer (-back) aims lower.
inline Vec3 pointerBack(Vec3 up,Vec3 back,float degrees){
    const float angle=degrees*3.14159265358979323846f/180.f;
    return up*std::sin(angle)+back*std::cos(angle);
}
struct Camera {
    Vec3 origin{};
    Vec3 forward{1,0,0},right{0,1,0},up{0,0,1};
    Vec3 worldDirection(Vec3 local)const{return forward*local.x+right*local.y+up*local.z;}
    Vec3 viewPoint(Vec3 world)const{
        auto v=world-origin;
        return {dot(v,right),-dot(v,up),dot(v,forward)};
    }
};
inline Camera composeEye(const Camera& body,const Orientation& head,Vec3 headDelta,
                         const Orientation& eye,Vec3 eyeOffset,float unitsPerMetre){
    Camera result;
    result.origin=body.origin+body.worldDirection(unrealDirection(headDelta+head.rotate(eyeOffset)))*unitsPerMetre;
    result.forward=body.worldDirection(unrealDirection(head.rotate(eye.back)))*-1.f;
    result.right=body.worldDirection(unrealDirection(head.rotate(eye.right)));
    result.up=body.worldDirection(unrealDirection(head.rotate(eye.up)));
    return result;
}
struct ReticleProjection { bool visible=false;float x=0,y=0,depth=0; };
// Stock zoom relative to the game's normal 75 degree view.
inline float scopeZoom(float fov){
    constexpr float half=3.14159265358979323846f/360.f;
    if(!std::isfinite(fov)||fov<1.f||fov>=75.f)return 1.f;
    return std::tan(75.f*half)/std::tan(fov*half);
}
// Steady a magnified aim: small hand tremor is damped, larger movement follows quickly.
// Angles are Unreal units; the result is the change to apply this frame.
inline int steadyAim(int current,int target,float delta){
    int difference=(target-current)&0xFFFF;if(difference>32767)difference-=65536;
    const float degrees=std::abs(difference)*360.f/65536.f;
    const float follow=1.f-std::exp(-std::max(0.f,std::min(delta,.05f))*(1.f+degrees*2.f)/.12f);
    return static_cast<int>(std::lround(difference*follow));
}
struct EyeResolution {int width,height;};
inline EyeResolution stepResolution(int width,bool up){
    constexpr EyeResolution presets[]={{960,960},{1440,1440},{1920,1920},{2400,2400},{2844,2900},{3200,3200}};
    if(up){for(auto p:presets)if(p.width>width)return p;return presets[5];}
    for(int i=5;i>=0;--i)if(presets[i].width<width)return presets[i];return presets[0];
}
// All UI corners live on one head-relative plane, then each eye projects the
// same points. Duplicating screen coordinates per eye does not define depth.
inline Vec3 hudPoint(const Camera& head,float u,float v,float distance,float width,float height){
    return head.origin+head.forward*distance+head.right*((u-.5f)*width)+head.up*((.5f-v)*height);
}
// Head-locked UI can be projected directly through the runtime eye transform.
// Going through UE1's quantized world camera adds avoidable motion to tiny text.
inline Vec3 hudTilt(Vec3 p,float downDegrees){
    const float angle=-downDegrees*3.14159265358979323846f/180.f,c=std::cos(angle),s=std::sin(angle);
    return {p.x,c*p.y-s*p.z,s*p.y+c*p.z};
}
inline Vec3 hudEyePoint(const Orientation& eye,Vec3 eyeOffset,float u,float v,float distance,float width,float height,float downDegrees=0){
    const Vec3 relative=hudTilt({(u-.5f)*width,(.5f-v)*height,-distance},downDegrees)-eyeOffset*48.f;
    return {dot(relative,eye.right),-dot(relative,eye.up),-dot(relative,eye.back)};
}
// One step per stick push: 1 for up, -1 for down. Mostly sideways pushes are
// turns. The stick must return near the middle before the next step.
// Reaching the side limit makes the whole push a turn until the stick recenters.
inline int stickStep(bool& armed,float x,float y,float push=.7f,float side=2.f){
    if(!std::isfinite(x)||!std::isfinite(y))return 0;
    if(std::abs(x)>=side){armed=false;return 0;}
    if(std::abs(y)<.35f){if(side>1||std::abs(x)<.25f)armed=true;return 0;}
    if(!armed||std::abs(y)<push||std::abs(y)<1.5f*std::abs(x))return 0;
    armed=false;return y>0?1:-1;
}
// Quest Touch controllers get the Quest layout's extra stick and Use behavior.
// Every other controller keeps the standard one. 0 or 1 overrides the choice.
inline bool questControls(int setting,const char* type){
    return setting<0?std::string_view(type?type:"")=="oculus_touch":setting!=0;
}
// Call on each touch-down with a millisecond clock. Two touches within the limit
// make one double tap; resting or a third touch does not repeat it.
inline bool doubleTap(unsigned& last,unsigned now,unsigned limit=400){
    const bool hit=last!=0&&now-last<=limit;
    last=hit?0:(now?now:1);
    return hit;
}
// Separates a quick press (1, on release) from a hold (2, while still held).
struct TapHold{bool wasDown=false,active=false,held=false;unsigned time=0;};
inline int tapHold(TapHold& s,bool down,bool usable,unsigned now,unsigned wait=350){
    const bool edge=down&&!s.wasDown;s.wasDown=down;
    if(!usable){s.active=false;return 0;}
    if(edge){s.active=true;s.held=false;s.time=now;}
    if(!s.active)return 0;
    if(!down){s.active=false;return s.held?0:1;}
    if(s.held||now-s.time<wait)return 0;
    s.held=true;return 2;
}
struct HudPointer {bool hit=false;float u=0,v=0;};
inline HudPointer intersectHud(Vec3 origin,Vec3 direction,float distance,float width,float height,float downDegrees=0){
    origin=hudTilt(origin,-downDegrees);direction=hudTilt(direction,-downDegrees);
    if(direction.z>=-.0001f||width<=0||height<=0)return {};
    const float t=(-distance-origin.z)/direction.z;if(!std::isfinite(t)||t<=0)return {};
    const auto hit=origin+direction*t;const float u=.5f+hit.x/width,v=.5f-hit.y/height;
    if(!std::isfinite(u)||!std::isfinite(v)||u<0||u>1||v<0||v>1)return {};
    return {true,u,v};
}
struct MoveAxes {float forward=0,right=0;};
inline int selectedPointer(int current,const bool pressed[2],const bool previous[2]){
    for(int hand=0;hand<2;++hand)if(pressed[hand]&&!previous[hand])current=hand;
    return current;
}
inline MoveAxes headRelativeMove(float forward,float right,Vec3 headForward){
    const float horizontal=std::sqrt(headForward.x*headForward.x+headForward.y*headForward.y);
    if(!std::isfinite(horizontal)||horizontal<.01f)return {forward,right};
    const float c=headForward.x/horizontal,s=headForward.y/horizontal;
    return {forward*c-right*s,forward*s+right*c};
}
inline MoveAxes stickAxes(float x,float y,float deadzone=.2f){
    if(!std::isfinite(x)||!std::isfinite(y))return {};
    const float magnitude=std::sqrt(x*x+y*y);
    if(magnitude<=deadzone)return {};
    const float scale=(std::min(1.f,magnitude)-deadzone)/((1.f-deadzone)*magnitude);
    return {y*scale,x*scale};
}
// Yaw change in Unreal units (65536 per turn). The squared response keeps small
// deflections precise. Input pumps can pass zero or negative deltas: ignore them.
inline int smoothTurn(float axis,float delta,float degreesPerSecond,float deadzone=.25f){
    if(!std::isfinite(axis)||!std::isfinite(delta)||delta<=0||delta>.25f||std::abs(axis)<deadzone)return 0;
    axis=std::max(-1.f,std::min(1.f,axis));
    return static_cast<int>(std::lround(axis*std::abs(axis)*std::min(delta,.05f)*degreesPerSecond*65536.f/360.f));
}
inline ReticleProjection projectTarget(const Camera& eye,Vec3 target,const float tangents[4]){
    const auto p=eye.viewPoint(target);
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||p.z<=0.5f)return {};
    const auto c=projectUnrealView(p,tangents);
    const float x=c.x/c.w,y=c.y/c.w;
    if(!std::isfinite(x)||!std::isfinite(y))return {};
    return {std::abs(x)<=1.f&&std::abs(y)<=1.f,x,y,p.z};
}
// The game's accuracy brackets are short, thin boxes at most 80 HUD units from
// the middle. Zoom-window borders in the same drawing are longer or further out.
inline bool accuracyBracket(float x,float y,float w,float h,float centreX,float centreY,float unit,float corner){
    const float reach=(82.f+corner)*unit,longest=(corner+.5f)*unit;
    return unit>0&&w<=longest&&h<=longest&&std::min(w,h)<=1.5f*unit&&
        x>=centreX-reach&&x+w<=centreX+reach&&y>=centreY-reach&&y+h<=centreY+reach;
}
// Offsets are tangents of the visual angle: right and down from the target.
inline ReticleProjection besideTarget(ReticleProjection target,float right,float down,const float tangents[4]){
    target.x+=right*2.f/std::abs(tangents[1]-tangents[0]);
    target.y-=down*2.f/std::abs(tangents[3]-tangents[2]);
    return target;
}
}
