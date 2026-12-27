#pragma once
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
