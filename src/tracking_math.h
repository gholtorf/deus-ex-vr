#pragma once
#include <cmath>

namespace seated {
struct Vec3 { float x, y, z; };
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
inline Vec3 unrealDirection(Vec3 v) { return {-v.z,v.x,v.y}; }
struct Clip { float x,y,z,w; };
// t is GetProjectionRaw output {left,right,top,bottom}. As in GetProjectionMatrix, the
// upper edge is at +t[3] and the lower edge at t[2] with Y up. p.y points down.
inline Clip projectUnrealView(Vec3 p,const float t[4]) {
    return {(2*p.x-(t[1]+t[0])*p.z)/(t[1]-t[0]),
            (-2*p.y-(t[3]+t[2])*p.z)/(t[3]-t[2]),p.z-0.5f,p.z};
}
inline Vec3 yawRotate(Vec3 v, float a) {
    const float c=std::cos(a), s=std::sin(a);
    return {c*v.x+s*v.z,v.y,-s*v.x+c*v.z};
}
// OpenVR right-handed coordinates: +X right, +Y up, forward is -Z.
// Keep pitch/roll and physical head translation; recenter only origin and yaw.
struct Anchor {
    Vec3 position{};
    float yaw=0;
    bool ready=false;
    void recenter(Vec3 p, Vec3 back) {
        position=p;
        // A near-vertical gaze cannot define yaw reliably. Retain the previous yaw.
        if (back.x*back.x+back.z*back.z>0.0001f) yaw=std::atan2(back.x,back.z);
        ready=true;
    }
    Vec3 direction(Vec3 v) const { return yawRotate(v,-yaw); }
    Vec3 point(Vec3 p) const { return direction(p-position)+Vec3{0,1.6f,0}; }
};
}
