#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include "../openvr_abi.h"
#include <stdexcept>
#include <vector>
#include <fstream>
#include <cstring>
#include <string>
#include "gpu.h"
using Microsoft::WRL::ComPtr;
static void hr(HRESULT h,const char* s){if(FAILED(h))throw std::runtime_error(s);}
struct GameTexture { ComPtr<ID3D11ShaderResourceView> view; };
struct GameGPU {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11Texture2D> eyes[2];
    ComPtr<ID3D11RenderTargetView> targets[3],preview;
    ComPtr<ID3D11ShaderResourceView> eyeViews[2];
    ComPtr<ID3D11DepthStencilView> depths[3];
    static constexpr int scopeSize=1024;
    ComPtr<ID3D11VertexShader> vs,mirrorVS;
    ComPtr<ID3D11PixelShader> ps,mirrorPS;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vertices,constants;
    ComPtr<ID3D11SamplerState> sampler,pointSampler;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11DepthStencilState> depth[3];
    ComPtr<ID3D11BlendState> blend[4];
    GameTexture *white=nullptr,*scope=nullptr;
    int width=0,height=0,previewWidth=0,previewHeight=0;
    bool uiPoint=true;
    float uiBrightness=1.f;
    struct TimingSlot {ComPtr<ID3D11Query> disjoint,start,end;bool pending=false;uint64_t id=0;};
    TimingSlot timing[6];bool timingEnabled=false;int activeTiming=-1;uint64_t timingCounter=0,lastTiming=0;double lastGpuMs=0;
    std::string adapterName;
    UINT vertexOffset=0;
    std::vector<GameVertex> pending;
    ComPtr<ID3D11ShaderResourceView> pendingTexture,pendingLight;
    int pendingEye=-1;
    unsigned pendingFlags=0;
    bool pendingUI=false,pendingHasLight=false;
    ~GameGPU(){gameGPUFreeTexture(white);gameGPUFreeTexture(scope);}
};
static void flushBatch(GameGPU*);
static const char* code=R"(
cbuffer Options:register(b0){float4 opt;};
Texture2D tex:register(t0); Texture2D light:register(t1); SamplerState smp:register(s0);
struct V{float4 p:POSITION;float4 uv:TEXCOORD0;float4 color:COLOR0;float4 fog:COLOR1;};
struct P{float4 p:SV_Position;float4 uv:TEXCOORD0;float4 color:COLOR0;float4 fog:COLOR1;};
P vs(V v){P p;p.p=v.p;p.uv=v.uv;p.color=v.color;p.fog=v.fog;return p;}
float4 ps(P p):SV_Target{
 float4 c=tex.Sample(smp,p.uv.xy);
 if(opt.x>0.5) clip(c.a-0.5);
 c*=p.color;
 if(opt.y>0.5)c.rgb*=light.Sample(smp,p.uv.zw).rgb*2;
 if(opt.z>0.5)c.rgb=c.rgb*(1-saturate(p.fog.a))+p.fog.rgb;
 c.rgb*=opt.w;return saturate(c);
}
P mirrorVS(uint id:SV_VertexID){P p=(P)0;p.uv=float4((id<<1)&2,id&2,0,0);p.p=float4(p.uv.xy*float2(2,-2)+float2(-1,1),0,1);return p;}
float4 mirrorPS(P p):SV_Target{return tex.Sample(smp,p.uv.xy);}
)";
GameGPU* gameGPUCreate(void* window,int adapterIndex,int width,int height) {
    auto g=new GameGPU;
    try {
        g->width=width;g->height=height;g->previewWidth=width;g->previewHeight=height;
        ComPtr<IDXGIFactory1> factory;hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"DXGI factory");
        ComPtr<IDXGIAdapter1> adapter;
        if(adapterIndex>=0)hr(factory->EnumAdapters1(adapterIndex,&adapter),"VR graphics adapter");
        else {
            // Explicit desktop simulation has no runtime-selected adapter.
            ComPtr<IDXGIFactory6> modern;
            if(SUCCEEDED(factory.As(&modern)))modern->EnumAdapterByGpuPreference(0,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&adapter));
            if(!adapter)hr(factory->EnumAdapters1(0,&adapter),"Desktop graphics adapter");
        }
        DXGI_ADAPTER_DESC1 description{};hr(adapter->GetDesc1(&description),"Adapter description");
        char name[256]{};WideCharToMultiByte(CP_UTF8,0,description.Description,-1,name,sizeof(name),nullptr,nullptr);g->adapterName=name;
        DXGI_SWAP_CHAIN_DESC sd{};sd.BufferDesc.Width=width;sd.BufferDesc.Height=height;
        sd.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;sd.SampleDesc.Count=1;sd.BufferCount=2;
        sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sd.OutputWindow=(HWND)window;sd.Windowed=TRUE;
        D3D_FEATURE_LEVEL level;
        hr(D3D11CreateDeviceAndSwapChain(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&sd,&g->swap,&g->device,&level,&g->ctx),"D3D11 game device");
        factory->MakeWindowAssociation((HWND)window,DXGI_MWA_NO_ALT_ENTER);
        ComPtr<ID3D11Texture2D> back;hr(g->swap->GetBuffer(0,IID_PPV_ARGS(&back)),"Preview backbuffer");
        hr(g->device->CreateRenderTargetView(back.Get(),nullptr,&g->preview),"Preview render target");
        D3D11_TEXTURE2D_DESC td{};td.Width=width;td.Height=height;td.MipLevels=1;td.ArraySize=1;
        td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;td.SampleDesc.Count=1;td.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        for(int e=0;e<2;++e){
            hr(g->device->CreateTexture2D(&td,nullptr,&g->eyes[e]),"Eye texture");
            hr(g->device->CreateRenderTargetView(g->eyes[e].Get(),nullptr,&g->targets[e]),"Eye target");
            hr(g->device->CreateShaderResourceView(g->eyes[e].Get(),nullptr,&g->eyeViews[e]),"Eye view");
            auto dd=td;dd.Format=DXGI_FORMAT_D32_FLOAT;dd.BindFlags=D3D11_BIND_DEPTH_STENCIL;
            ComPtr<ID3D11Texture2D> depth;hr(g->device->CreateTexture2D(&dd,nullptr,&depth),"Depth texture");
            hr(g->device->CreateDepthStencilView(depth.Get(),nullptr,&g->depths[e]),"Depth target");
        }
        {td.Width=td.Height=GameGPU::scopeSize;ComPtr<ID3D11Texture2D> color,depth;g->scope=new GameTexture;
            hr(g->device->CreateTexture2D(&td,nullptr,&color),"Scope texture");hr(g->device->CreateRenderTargetView(color.Get(),nullptr,&g->targets[2]),"Scope target");
            hr(g->device->CreateShaderResourceView(color.Get(),nullptr,&g->scope->view),"Scope view");
            td.Format=DXGI_FORMAT_D32_FLOAT;td.BindFlags=D3D11_BIND_DEPTH_STENCIL;hr(g->device->CreateTexture2D(&td,nullptr,&depth),"Scope depth");
            hr(g->device->CreateDepthStencilView(depth.Get(),nullptr,&g->depths[2]),"Scope depth target");}
        auto compile=[&](const char* name,const char* profile){ComPtr<ID3DBlob>b,errors;auto result=D3DCompile(code,strlen(code),"game",nullptr,nullptr,name,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,&b,&errors);if(FAILED(result))throw std::runtime_error(errors?(const char*)errors->GetBufferPointer():"Shader compilation");return b;};
        auto v=compile("vs","vs_5_0"),p=compile("ps","ps_5_0"),mv=compile("mirrorVS","vs_5_0"),mp=compile("mirrorPS","ps_5_0");
        hr(g->device->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&g->vs),"Game vertex shader");
        hr(g->device->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&g->ps),"Game pixel shader");
        hr(g->device->CreateVertexShader(mv->GetBufferPointer(),mv->GetBufferSize(),nullptr,&g->mirrorVS),"Preview vertex shader");
        hr(g->device->CreatePixelShader(mp->GetBufferPointer(),mp->GetBufferSize(),nullptr,&g->mirrorPS),"Preview pixel shader");
        D3D11_INPUT_ELEMENT_DESC il[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,16,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,32,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",1,DXGI_FORMAT_R32G32B32A32_FLOAT,0,48,D3D11_INPUT_PER_VERTEX_DATA,0}};
        hr(g->device->CreateInputLayout(il,4,v->GetBufferPointer(),v->GetBufferSize(),&g->layout),"Vertex layout");
        D3D11_BUFFER_DESC bd{};bd.ByteWidth=sizeof(GameVertex)*65536;bd.Usage=D3D11_USAGE_DYNAMIC;bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;bd.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        hr(g->device->CreateBuffer(&bd,nullptr,&g->vertices),"Vertex buffer");
        bd={};bd.ByteWidth=16;bd.Usage=D3D11_USAGE_DEFAULT;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        hr(g->device->CreateBuffer(&bd,nullptr,&g->constants),"Draw constants");
        D3D11_SAMPLER_DESC ss{};ss.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;ss.AddressU=ss.AddressV=ss.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;ss.MaxLOD=D3D11_FLOAT32_MAX;
        hr(g->device->CreateSamplerState(&ss,&g->sampler),"Texture sampler");ss.Filter=D3D11_FILTER_MIN_MAG_MIP_POINT;
        hr(g->device->CreateSamplerState(&ss,&g->pointSampler),"Point sampler");
        D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
        hr(g->device->CreateRasterizerState(&rs,&g->raster),"Rasterizer");
        for(int i=0;i<3;++i){D3D11_DEPTH_STENCIL_DESC ds{};ds.DepthEnable=i!=2;ds.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;ds.DepthWriteMask=i==0?D3D11_DEPTH_WRITE_MASK_ALL:D3D11_DEPTH_WRITE_MASK_ZERO;hr(g->device->CreateDepthStencilState(&ds,&g->depth[i]),"Depth state");}
        for(int i=0;i<4;++i){D3D11_BLEND_DESC b{};auto& rt=b.RenderTarget[0];rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;rt.BlendEnable=i!=0;rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;rt.SrcBlendAlpha=D3D11_BLEND_ONE;rt.DestBlendAlpha=D3D11_BLEND_ZERO;
            rt.SrcBlend=i==1?D3D11_BLEND_ONE:i==2?D3D11_BLEND_DEST_COLOR:D3D11_BLEND_SRC_ALPHA;
            rt.DestBlend=i==1?D3D11_BLEND_INV_SRC_COLOR:i==2?D3D11_BLEND_SRC_COLOR:D3D11_BLEND_INV_SRC_ALPHA;
            hr(g->device->CreateBlendState(&b,&g->blend[i]),"Blend state");}
        const unsigned char white[]={255,255,255,255};g->white=gameGPUTexture(g,1,1,white);
        return g;
    }catch(...){delete g;throw;}
}
void gameGPUDestroy(GameGPU* g){delete g;}
void gameGPUUIFilter(GameGPU* g,bool point){flushBatch(g);g->uiPoint=point;}
void gameGPUUIBrightness(GameGPU* g,float value){flushBatch(g);g->uiBrightness=value<.5f?.5f:value>1.f?1.f:value;}
void gameGPUEnableTiming(GameGPU* g){
    for(auto& s:g->timing){D3D11_QUERY_DESC d{D3D11_QUERY_TIMESTAMP_DISJOINT,0};hr(g->device->CreateQuery(&d,&s.disjoint),"GPU timing disjoint");
        d.Query=D3D11_QUERY_TIMESTAMP;hr(g->device->CreateQuery(&d,&s.start),"GPU timing start");hr(g->device->CreateQuery(&d,&s.end),"GPU timing end");}
    g->timingEnabled=true;
}
bool gameGPUTiming(GameGPU* g,double& milliseconds,uint64_t& sample){
    if(!g->timingEnabled)return false;
    for(auto& s:g->timing)if(s.pending){D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};UINT64 a=0,b=0;
        if(g->ctx->GetData(s.disjoint.Get(),&disjoint,sizeof(disjoint),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK||
           g->ctx->GetData(s.start.Get(),&a,sizeof(a),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK||g->ctx->GetData(s.end.Get(),&b,sizeof(b),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK)continue;
        s.pending=false;if(!disjoint.Disjoint&&disjoint.Frequency&&b>=a&&s.id>g->lastTiming){g->lastGpuMs=1000.*double(b-a)/double(disjoint.Frequency);g->lastTiming=s.id;}
    }
    milliseconds=g->lastGpuMs;sample=g->lastTiming;return sample!=0;
}
void gameGPUResizeEyes(GameGPU* g,int width,int height){
    if(width==g->width&&height==g->height)return;
    // Build a complete replacement before releasing the currently working pair.
    ComPtr<ID3D11Texture2D> eyes[2];ComPtr<ID3D11RenderTargetView> targets[2];
    ComPtr<ID3D11ShaderResourceView> views[2];ComPtr<ID3D11DepthStencilView> depths[2];
    D3D11_TEXTURE2D_DESC td{};td.Width=width;td.Height=height;td.MipLevels=1;td.ArraySize=1;
    td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;td.SampleDesc.Count=1;td.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    for(int e=0;e<2;++e){hr(g->device->CreateTexture2D(&td,nullptr,&eyes[e]),"Resize eye texture");
        hr(g->device->CreateRenderTargetView(eyes[e].Get(),nullptr,&targets[e]),"Resize eye target");
        hr(g->device->CreateShaderResourceView(eyes[e].Get(),nullptr,&views[e]),"Resize eye view");
        auto dd=td;dd.Format=DXGI_FORMAT_D32_FLOAT;dd.BindFlags=D3D11_BIND_DEPTH_STENCIL;ComPtr<ID3D11Texture2D> depth;
        hr(g->device->CreateTexture2D(&dd,nullptr,&depth),"Resize eye depth");hr(g->device->CreateDepthStencilView(depth.Get(),nullptr,&depths[e]),"Resize depth target");}
    flushBatch(g);g->ctx->OMSetRenderTargets(0,nullptr,nullptr);ID3D11ShaderResourceView* none[2]={};g->ctx->PSSetShaderResources(0,2,none);
    for(int e=0;e<2;++e){g->eyes[e]=eyes[e];g->targets[e]=targets[e];g->eyeViews[e]=views[e];g->depths[e]=depths[e];}
    g->width=width;g->height=height;
}
const char* gameGPUAdapterName(GameGPU* g){return g->adapterName.c_str();}
void gameGPUBegin(GameGPU* g,const float clear[4]){
    flushBatch(g);
    if(g->timingEnabled){double ms;uint64_t sample;gameGPUTiming(g,ms,sample);const int slot=static_cast<int>(g->timingCounter++%6);g->activeTiming=-1;
        if(!g->timing[slot].pending){auto& s=g->timing[slot];s.id=g->timingCounter;g->ctx->Begin(s.disjoint.Get());g->ctx->End(s.start.Get());g->activeTiming=slot;}}
    g->vertexOffset=0;
    ID3D11ShaderResourceView* none[2]={};g->ctx->PSSetShaderResources(0,2,none);
    for(int e=0;e<3;++e){g->ctx->ClearRenderTargetView(g->targets[e].Get(),clear);g->ctx->ClearDepthStencilView(g->depths[e].Get(),D3D11_CLEAR_DEPTH,1,0);}
}
void gameGPUClearDepth(GameGPU* g,int eye){flushBatch(g);for(int e=eye<0?0:eye;e<(eye<0?2:eye+1);++e)g->ctx->ClearDepthStencilView(g->depths[e].Get(),D3D11_CLEAR_DEPTH,1,0);}
GameTexture* gameGPUTexture(GameGPU* g,int width,int height,const unsigned char* rgba){
    auto t=new GameTexture;
    try{D3D11_TEXTURE2D_DESC td{};td.Width=width;td.Height=height;td.MipLevels=1;td.ArraySize=1;td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_IMMUTABLE;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{rgba,static_cast<UINT>(width*4),0};ComPtr<ID3D11Texture2D> texture;
        hr(g->device->CreateTexture2D(&td,&init,&texture),"Game texture upload");hr(g->device->CreateShaderResourceView(texture.Get(),nullptr,&t->view),"Game texture view");return t;
    }catch(...){delete t;throw;}
}
void gameGPUFreeTexture(GameTexture* t){delete t;}
GameTexture* gameGPUScope(GameGPU* g){
    // It cannot be sampled while still bound as the render target.
    flushBatch(g);g->ctx->OMSetRenderTargets(0,nullptr,nullptr);return g->scope;
}
void gameGPUDraw(GameGPU* g,int eye,const GameVertex* verts,int count,GameTexture* texture,GameTexture* lightmap,unsigned flags,bool ui){
    if(count<=0||count>65536||(flags&1))return;
    flags&=(2|4|0x40|0x800|0x40000000);
    auto diffuse=(texture?texture:g->white)->view.Get();auto light=(lightmap?lightmap:g->white)->view.Get();
    if(!g->pending.empty() && (g->pendingEye!=eye || g->pendingFlags!=flags || g->pendingUI!=ui || g->pendingTexture.Get()!=diffuse || g->pendingLight.Get()!=light || g->pending.size()+count>65536))flushBatch(g);
    if(g->pending.empty()){g->pendingEye=eye;g->pendingFlags=flags;g->pendingUI=ui;g->pendingTexture=diffuse;g->pendingLight=light;g->pendingHasLight=lightmap!=nullptr;}
    g->pending.insert(g->pending.end(),verts,verts+count);
}
static void flushBatch(GameGPU* g){
    if(g->pending.empty())return;
    const int count=static_cast<int>(g->pending.size()),eye=g->pendingEye;const unsigned flags=g->pendingFlags;const bool ui=g->pendingUI;
    const GameVertex* verts=g->pending.data();
    if(g->vertexOffset+count>65536)g->vertexOffset=0;
    const UINT first=g->vertexOffset;
    D3D11_MAPPED_SUBRESOURCE mapped{};hr(g->ctx->Map(g->vertices.Get(),0,first?D3D11_MAP_WRITE_NO_OVERWRITE:D3D11_MAP_WRITE_DISCARD,0,&mapped),"Vertex upload");
    memcpy(static_cast<GameVertex*>(mapped.pData)+first,verts,count*sizeof(GameVertex));g->ctx->Unmap(g->vertices.Get(),0);g->vertexOffset+=count;
    UINT stride=sizeof(GameVertex),offset=0;ID3D11Buffer* vb=g->vertices.Get();g->ctx->IASetVertexBuffers(0,1,&vb,&stride,&offset);g->ctx->IASetInputLayout(g->layout.Get());g->ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g->ctx->VSSetShader(g->vs.Get(),nullptr,0);g->ctx->PSSetShader(g->ps.Get(),nullptr,0);g->ctx->RSSetState(g->raster.Get());
    float options[]={flags&2?1.f:0.f,g->pendingHasLight?1.f:0.f,flags&0x40000000?1.f:0.f,ui&&!(flags&0x40)&&g->pendingTexture.Get()!=g->scope->view.Get()?g->uiBrightness:1.f};g->ctx->UpdateSubresource(g->constants.Get(),0,nullptr,options,0,0);ID3D11Buffer* cb=g->constants.Get();g->ctx->PSSetConstantBuffers(0,1,&cb);
    ID3D11ShaderResourceView* views[]={g->pendingTexture.Get(),g->pendingLight.Get()};g->ctx->PSSetShaderResources(0,2,views);
    const bool scope=g->pendingTexture.Get()==g->scope->view.Get();
    ID3D11SamplerState* sampler=(scope?false:ui?g->uiPoint:(flags&0x800)!=0)?g->pointSampler.Get():g->sampler.Get();g->ctx->PSSetSamplers(0,1,&sampler);
    const bool translucent=(flags&(4|0x40))!=0;int blend=(flags&4)?1:(flags&0x40)?2:0;
    g->ctx->OMSetBlendState(g->blend[blend].Get(),nullptr,0xffffffff);g->ctx->OMSetDepthStencilState(g->depth[ui?2:translucent?1:0].Get(),0);
    D3D11_VIEWPORT vp{0,0,static_cast<float>(eye==2?GameGPU::scopeSize:g->width),static_cast<float>(eye==2?GameGPU::scopeSize:g->height),0,1};g->ctx->RSSetViewports(1,&vp);
    for(int e=eye<0?0:eye;e<(eye<0?2:eye+1);++e){ID3D11RenderTargetView* target=g->targets[e].Get();g->ctx->OMSetRenderTargets(1,&target,g->depths[e].Get());g->ctx->Draw(count,first);}
    g->pending.clear();
}
bool gameGPUFinish(GameGPU* g,bool submit,bool mirror){
    flushBatch(g);
    if(g->activeTiming>=0){auto& s=g->timing[g->activeTiming];g->ctx->End(s.end.Get());g->ctx->End(s.disjoint.Get());s.pending=true;g->activeTiming=-1;}
    bool accepted=submit;
    g->ctx->OMSetRenderTargets(0,nullptr,nullptr);
    if(submit){for(int e=0;e<2;++e){vr::Texture_t t{g->eyes[e].Get(),vr::TextureType_DirectX,vr::ColorSpace_Gamma};auto result=vr::VRCompositor()->Submit(static_cast<vr::EVREye>(e),&t);if(result)accepted=false;if(result && result!=vr::VRCompositorError_DoNotHaveFocus)throw std::runtime_error("Game eye submission error "+std::to_string(result));}}
    if(mirror){ID3D11RenderTargetView* target=g->preview.Get();g->ctx->OMSetRenderTargets(1,&target,nullptr);g->ctx->OMSetDepthStencilState(g->depth[2].Get(),0);g->ctx->OMSetBlendState(g->blend[0].Get(),nullptr,0xffffffff);
        D3D11_VIEWPORT previewVP{0,0,static_cast<float>(g->previewWidth),static_cast<float>(g->previewHeight),0,1};g->ctx->RSSetViewports(1,&previewVP);
        ID3D11ShaderResourceView* view=g->eyeViews[0].Get();g->ctx->PSSetShaderResources(0,1,&view);g->ctx->IASetInputLayout(nullptr);g->ctx->VSSetShader(g->mirrorVS.Get(),nullptr,0);g->ctx->PSSetShader(g->mirrorPS.Get(),nullptr,0);g->ctx->Draw(3,0);
        hr(g->swap->Present(0,0),"Game preview present");ID3D11ShaderResourceView* none=nullptr;g->ctx->PSSetShaderResources(0,1,&none);}
    g->ctx->Flush();
    return accepted;
}
void gameGPUCapture(GameGPU* g,const char* prefix){
    for(int e=0;e<2;++e){D3D11_TEXTURE2D_DESC td{};g->eyes[e]->GetDesc(&td);td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;ComPtr<ID3D11Texture2D> staging;hr(g->device->CreateTexture2D(&td,nullptr,&staging),"Capture staging");g->ctx->CopyResource(staging.Get(),g->eyes[e].Get());D3D11_MAPPED_SUBRESOURCE m{};hr(g->ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&m),"Capture readback");
        std::ofstream out(std::string(prefix)+(e==0?"-left.bmp":"-right.bmp"),std::ios::binary);BITMAPFILEHEADER fh{};BITMAPINFOHEADER ih{};fh.bfType=0x4d42;fh.bfOffBits=sizeof(fh)+sizeof(ih);fh.bfSize=fh.bfOffBits+td.Width*td.Height*4;ih.biSize=sizeof(ih);ih.biWidth=td.Width;ih.biHeight=-static_cast<LONG>(td.Height);ih.biPlanes=1;ih.biBitCount=32;ih.biCompression=BI_RGB;out.write((char*)&fh,sizeof(fh));out.write((char*)&ih,sizeof(ih));
        std::vector<unsigned char> row(td.Width*4);for(UINT y=0;y<td.Height;++y){auto src=(unsigned char*)m.pData+y*m.RowPitch;for(UINT x=0;x<td.Width;++x){row[x*4]=src[x*4+2];row[x*4+1]=src[x*4+1];row[x*4+2]=src[x*4];row[x*4+3]=255;}out.write((char*)row.data(),row.size());}g->ctx->Unmap(staging.Get(),0);}
}
