#pragma once
#include <cstdint>
struct GameVertex {
    float x,y,z,w;
    float u,v,lu,lv;
    float r,g,b,a;
    float fr,fg,fb,fa;
};
struct GameGPU;
struct GameTexture;
GameGPU* gameGPUCreate(void* window,int adapter,int width,int height);
const char* gameGPUAdapterName(GameGPU*);
void gameGPUResizeEyes(GameGPU*,int width,int height);
void gameGPUUIFilter(GameGPU*,bool point);
void gameGPUUIBrightness(GameGPU*,float value);
void gameGPUEnableTiming(GameGPU*);
bool gameGPUTiming(GameGPU*,double& gpuMilliseconds,uint64_t& sample);
void gameGPUDestroy(GameGPU*);
void gameGPUBegin(GameGPU*,const float clear[4]);
void gameGPUClearDepth(GameGPU*,int eye);
GameTexture* gameGPUTexture(GameGPU*,int width,int height,const unsigned char* rgba);
void gameGPUFreeTexture(GameTexture*);
// The scope picture drawn as eye 2. Valid until the next frame begins.
GameTexture* gameGPUScope(GameGPU*);
// eye -1 draws a UI primitive into both eyes; 0/1 selects a world view, 2 the scope picture.
void gameGPUDraw(GameGPU*,int eye,const GameVertex*,int count,GameTexture*,GameTexture* lightmap,unsigned flags,bool ui);
bool gameGPUFinish(GameGPU*,bool submit,bool mirror);
void gameGPUCapture(GameGPU*,const char* prefix);
