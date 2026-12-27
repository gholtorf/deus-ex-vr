#include "tracking_math.h"
#include <iostream>
#include <stdexcept>
static void near(float a,float b) { if(std::abs(a-b)>0.0001f) throw std::runtime_error("Tracking transform mismatch"); }
static void same(seated::Vec3 a,seated::Vec3 b) { near(a.x,b.x); near(a.y,b.y); near(a.z,b.z); }
int main() {
    using namespace seated;
    Anchor anchor;
    anchor.recenter({2,3,4},{0,0,1});
    same(anchor.point({2,3,4}),{0,1.6f,0});
    same(anchor.point({2.1f,3.2f,3.7f}),{0.1f,1.8f,-0.3f});
    // Recenter facing 90 degrees away; physical forward becomes room forward.
    anchor.recenter({2,3,4},{1,0,0});
    same(anchor.direction({1,0,0}),{0,0,1});
    same(anchor.direction({0,1,0}),{0,1,0});
    same(anchor.point({1.5f,3,4}),{0,1.6f,-0.5f});
    // Pitch survives yaw recenter; eye separation stays 64 mm.
    same(anchor.direction({0.8f,0.6f,0}),{0,0.6f,0.8f});
    const auto left=anchor.direction({0,0,0.032f}),right=anchor.direction({0,0,-0.032f});
    near(std::sqrt((right.x-left.x)*(right.x-left.x)+(right.z-left.z)*(right.z-left.z)),0.064f);
    const auto yaw=anchor.yaw;
    anchor.recenter({0,0,0},{0,1,0}); near(anchor.yaw,yaw);
    same(unrealDirection({0,0,-1}),{1,0,0});
    same(unrealDirection({1,0,0}),{0,1,0});
    same(unrealDirection({0,1,0}),{0,0,1});
    // Asymmetric projection must map each physical frustum boundary to its clip edge.
    const float t[]={-1.2f,0.8f,-0.9f,1.1f};
    auto clip=projectUnrealView({t[0]*10,0,10},t);near(clip.x/clip.w,-1);
    clip=projectUnrealView({t[1]*10,0,10},t);near(clip.x/clip.w,1);
    clip=projectUnrealView({0,-t[3]*10,10},t);near(clip.y/clip.w,1);
    clip=projectUnrealView({0,-t[2]*10,10},t);near(clip.y/clip.w,-1);
    clip=projectUnrealView({(t[0]+t[1])*5,-(t[2]+t[3])*5,10},t);near(clip.x,0);near(clip.y,0);
    // Quest 3 left eye: GetProjectionMatrix has m[0][2]=-0.242513 and m[1][2]=-0.193187.
    const float quest[]={-1.376382f,0.839100f,-1.428148f,0.965689f};
    clip=projectUnrealView({0,0,10},quest);near(clip.x/clip.w,0.242513f);near(clip.y/clip.w,0.193187f);
    std::cout<<"Passed: seated origin, translation, yaw, pitch preservation, eye separation, vertical gaze, Unreal axes, asymmetric projection.\n";
}
