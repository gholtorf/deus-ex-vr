#include "sdk.h"
#include "gpu.h"
#include "../view_math.h"
#include "control_menu.h"
#include "texture_pixels.h"
static_assert(sizeof(FColor)==4&&offsetof(FColor,R)==0&&offsetof(FColor,G)==1&&offsetof(FColor,B)==2,"Unexpected supported SDK palette layout");

class UVRRenderDevice;
struct GameState;
static GameState* active=nullptr;
using MasterFn=FSceneNode*(__thiscall*)(URenderBase*,UViewport*,FVector,FRotator,FScreenBounds*);
using WorldFn=void(__thiscall*)(URenderBase*,FSceneNode*);
using ActorFn=void(__thiscall*)(URenderBase*,FSceneNode*,AActor*);
using HudFn=void(__thiscall*)(UObject*,void*);
using ReadInputFn=void(__thiscall*)(UInput*,FLOAT,FOutputDevice&);
using ProcessEventFn=void(__thiscall*)(UObject*,UFunction*,void*,void*);
using LoadMapFn=ULevel*(__thiscall*)(UGameEngine*,const FURL&,UPendingLevel*,const TMap<FString,FString>*,FString&);
static void restoreFrameTargetHook(GameState*);
static bool diagnosticObjectCall(UObject*,const TCHAR*,UObject*);
static void __fastcall readInputHook(UInput*,void*,FLOAT,FOutputDevice&);
static seated::Vec3 col(const vr::HmdMatrix34_t&,int);
static FSceneNode* __fastcall masterHook(URenderBase*,void*,UViewport*,FVector,FRotator,FScreenBounds*);
static void __fastcall worldHook(URenderBase*,void*,FSceneNode*);
static void __fastcall actorHook(URenderBase*,void*,FSceneNode*,AActor*);
static void drawAimReticle(GameState*);
static GameTexture* texture(GameState*,FTextureInfo*,bool);
// Half-width of the round scope picture as a tangent: about 35 degrees across.
static constexpr float scopeTangent=.32f;
static void __fastcall hudDrawHook(UObject*,void*,void*);
static void __fastcall hudPostHook(UObject*,void*,void*);

struct GameState {
    GameGPU* gpu=nullptr;
    vr::IVRSystem* vr=nullptr;
    UVRRenderDevice* owner=nullptr;
    URenderBase* render=nullptr;
    void** originalTable=nullptr;
    void* hookTable[64]{};
    MasterFn master=nullptr;
    WorldFn world=nullptr;
    ActorFn actor=nullptr;
    AActor* renderingActor=nullptr;
    bool renderingWeapon=false;
    UViewport* viewport=nullptr;
    FVector gameLocation;
    FVector aimPoint;
    FVector aimOrigin,aimDirection;
    FRotator aimRotation;
    FRotator gameRotation;
    FCoords eyeCoords[3];
    seated::Camera eyeCameras[3];
    seated::Camera headCamera;
    float hudDistance=96.f,hudWidth=115.2f;
    int eyeResolution=960,requestedResolution=960;
    int eyeResolutionHeight=960,requestedResolutionHeight=960;
    float hudRatio=1.2f;
    float hudDownDegrees=0,menuDownDegrees=0;
    float viewModelScale=1.f;
    bool nativeMenuOpen=false;
    // Conversation choice picked with the stick; the pointer waits until it moves away.
    bool choiceArmed=false,stickChoice=false,choiceHeld=false;
    float choiceU=0,choiceV=0;
    bool uiPoint=true,visualDirty=false;
    float uiBrightness=1.f;
    bool benchmark=false;
    LARGE_INTEGER cpuRenderStart{},cpuFrequency{};
    FILE* timingAudit=nullptr;
    bool simVisual=false;
    uint64_t lastSenseLog=~uint64_t(0);
    uint64_t hudPlaneDraws=0,legacyCrosshairSuppressed=0;
    std::unordered_map<uint64_t,bool> loggedTiles;
    UInput* input=nullptr;
    void** inputOriginalTable=nullptr;
    void* inputTable[64]{};
    ReadInputFn readInput=nullptr;
    UGameEngine* engine=nullptr;
    void** engineOriginalTable=nullptr;
    void* engineTable[128]{};
    LoadMapFn loadMap=nullptr;
    bool loading=false,inputWaitingForWorld=false;
    bool headRelativeMovement=true,senseMovement=true;
    vr::VRActionSetHandle_t moveSet=vr::k_ulInvalidActionSetHandle;
    vr::VRActionHandle_t moveAction=vr::k_ulInvalidActionHandle;
    bool inputActionsReady=false;
    // Extras of the Quest Touch layout; see updateQuestControls.
    int questSetting=-1; // -1 picks by controller type.
    bool questControls=false;
    float beltPush=.85f; // 0 turns off belt steps on the right stick.
    bool beltArmed=false,tabArmed=false; // Right stick is ready for another step.
    seated::TapHold ammoPress,augPress;
    int augKey=-1; // Chosen augmentation, 0 for F3 through 9 for F12.
    unsigned tapTime[2]{};
    bool walkToggle=false,walkInjected=false;
    // Use while carrying an object: one press throws, a second quick press sets it down.
    bool usePressed=false,useSwallow=false,dropPending=false;
    DWORD dropTime=0;
    // Menu grip: the inventory stays open while it is held. A press closes any other window.
    bool menuPending=false,gripWindow=false;
    int gripCloses=0;
    DWORD menuTime=0;
    vr::VRActionHandle_t buttonActions[16]{};
    bool buttonHeld[16]{},fireInjected=false,useInjected=false,duckInjected=false;
    bool crouchToggle=false,consumeFire=false;
    APlayerPawn* controlsPawn=nullptr;
    ControlMenu menu;
    vr::VRActionHandle_t menuAxis=vr::k_ulInvalidActionHandle;
    bool headLean=true,leanCompensate=false;
    bool headLeanActive=false;
    float leanDeadzone=.04f,leanTiltDeadzone=8.f,leanMax=12.f,leanTarget=0;
    uint64_t buttonPresses=0;
    vr::VRActionHandle_t pointerActions[2]{};
    bool gripHeld[2]{};
    int pointerHand=-1;
    bool pointerPitchAuto=true;
    float pointerPitch=0;
    bool controllerAim=false;
    bool independentAim=false;
    FRotator controllerViewBase,lastAimRotation;
    APlayerPawn* viewPawn=nullptr;
    APlayerPawn* pointerPawn=nullptr;
    uint64_t worldPointerUpdates=0;
    float turnSpeed=0;
    uint64_t turnFrame=~uint64_t(0);
    uint64_t menuPointerUpdates=0;
    bool simButtons=false;
    int simButtonTick=0;
    uint64_t simButtonFrame=~uint64_t(0);
    DWORD simButtonTime=0;
    FILE* buttonAudit=nullptr;
    vr::TrackedDeviceIndex_t movementSource=vr::k_unTrackedDeviceIndexInvalid;
    uint64_t inputHookCalls=0,stickActiveTicks=0,moveAppliedTicks=0;
    uint64_t inputDiagnosticFrame=~uint64_t(0);
    bool simMovement=false;
    bool simLean=false;
    float leanElapsed=0;
    int leanPhase=-1;
    FVector leanStart;
    FILE* leanAudit=nullptr;
    int simLoadSlot=-1;
    bool simLoadIssued=false;
    int simLoadRemaining=0;
    uint64_t simLoadNextFrame=300;
    float movementElapsed=0;
    int movementPhase=-1;
    FVector movementStart;
    FRotator movementAim;
    FILE* movementAudit=nullptr;
    vr::HmdMatrix34_t eyeToHead[2]{};
    seated::Anchor anchor;
    vr::TrackedDevicePose_t pose{};
    std::unordered_map<uint64_t,GameTexture*> textures;
    std::vector<GameVertex> scratchVertices;
    uint64_t frames=0,stereoFrames=0,submittedFrames=0,masterCalls=0,worldCalls=0,drawCalls=0;
    int eye=-1,width=960,height=960,testSeconds=0,captureFrame=90;
    DWORD started=0;
    bool tracking=false,recenterDown=false,initializedVR=false,haveCamera=false,haveEyeViews=false,normalizedViewport=false;
    bool startMapRequested=false,recenterRequested=false;
    bool desktopSimulation=false,simScenario=false,simSetup=false,simEquip=false;
    bool pendingAudit=false;
    float simYaw=0,simPitch=0,simRoll=0;
    seated::Vec3 simPosition{};
    int simMapFrames=0,simPhase=-1,auditRows=0;
    uint64_t aimMutationViolations=0,postWorldMeshes=0,reticleDraws=0;
    uint64_t weaponActorCalls=0,weaponMeshDraws=0;
    bool crosshairWanted=false,reticleRequested=false;
    UClass* hudClass=nullptr;
    UObject* hudObject=nullptr;
    void** hudOriginalTable=nullptr;
    void* hudTable[256]{};
    HudFn hudDraw=nullptr,hudPost=nullptr;
    bool targetHudPass=false,reprojectTargetHud=false;
    uint64_t targetHudDraws=0,targetHudHookFrames=0;
    UObject* targetWindow=nullptr;
    void** targetOriginalTable=nullptr;
    void* targetTable[256]{};
    ProcessEventFn targetProcess=nullptr;
    UObject* augWindow=nullptr;
    void** augOriginalTable=nullptr;
    void* augTable[256]{};
    ProcessEventFn augProcess=nullptr;
    bool augDrawPass=false;
    bool frobDrawPass=false,labelAnchorReady=false;
    int frobSolidTiles=0;
    float labelAnchorX=0,labelAnchorY=0,targetTextScale=1.35f;
    uint64_t targetDrawEvents=0,targetLabelTiles=0;
    float cameraMathError=0;
    ULevel* currentLevel=nullptr;
    AActor* diagnosticTarget=nullptr;
    wchar_t iniPath[MAX_PATH]{};
    wchar_t levelName[128]{};
    FILE* audit=nullptr;
    wchar_t startMap[128]{};
    float tangents[3][4]{};
    // Magnified scope picture, rendered as eye 2 from the gun's aim.
    float scopeZoom=1,aimDelta=0;
    bool scopeReady=false;
    ~GameState(){
        restoreFrameTargetHook(this);
        if(input&&*(void***)input==inputTable)*(void***)input=inputOriginalTable;
        if(render && *(void***)render==hookTable) *(void***)render=originalTable;
        if(engine&&*(void***)engine==engineTable)*(void***)engine=engineOriginalTable;
        for(auto& t:textures) gameGPUFreeTexture(t.second);
        menu.release();
        if(initializedVR && vr::VRCompositor()) vr::VRCompositor()->ClearLastSubmittedFrame();
        gameGPUDestroy(gpu);
        if(initializedVR)vr::VR_Shutdown();
        if(audit)fclose(audit);
        if(movementAudit)fclose(movementAudit);
        if(buttonAudit)fclose(buttonAudit);
        if(timingAudit)fclose(timingAudit);
        if(leanAudit)fclose(leanAudit);
    }
};
static seated::Vec3 plain(FVector v){return {v.X,v.Y,v.Z};}
static FVector engine(seated::Vec3 v){return FVector(v.x,v.y,v.z);}
static seated::Orientation orientation(const vr::HmdMatrix34_t& m){return {{m.m[0][0],m.m[1][0],m.m[2][0]},{m.m[0][1],m.m[1][1],m.m[2][1]},{m.m[0][2],m.m[1][2],m.m[2][2]}};}
static void simulationPose(GameState* s){
    auto basis=seated::headOrientation(s->simYaw,s->simPitch,s->simRoll);
    auto& m=s->pose.mDeviceToAbsoluteTracking;
    const seated::Vec3 columns[]={basis.right,basis.up,basis.back,s->simPosition};
    for(int i=0;i<4;++i){m.m[0][i]=columns[i].x;m.m[1][i]=columns[i].y;m.m[2][i]=columns[i].z;}
    s->pose.bPoseIsValid=true;s->pose.bDeviceIsConnected=true;s->pose.eTrackingResult=vr::TrackingResult_Running_OK;
}
struct SimulationCase {const char* name;float yaw,pitch,roll;seated::Vec3 position;};
static constexpr SimulationCase simulationCases[]={
    {"neutral",0,0,0,{}},{"look_right",30,0,0,{}},{"look_left",-30,0,0,{}},
    {"look_up",0,20,0,{}},{"look_down",0,-20,0,{}},{"roll",0,0,20,{}},
    {"lean_right",0,0,0,{0.15f,0,0}},{"lean_forward",0,0,0,{0,0,-0.15f}}
};
static UObject* propertyObject(UObject* actor,const TCHAR* name){
    auto property=FindField<UObjectProperty>(actor->GetClass(),name);
    if(!property||property->ArrayDim!=1||property->ElementSize!=sizeof(UObject*)||property->Offset<0||property->Offset+property->ElementSize>actor->GetClass()->PropertiesSize)return nullptr;
    auto value=*(UObject**)((BYTE*)actor+property->Offset);
    return value;
}
static AActor* objectProperty(AActor* actor,const TCHAR* name){auto value=propertyObject(actor,name);return value&&value->IsA(AActor::StaticClass())?(AActor*)value:nullptr;}
static std::string objectName(UObject* object){
    if(!object)return "None";char name[256]{};WideCharToMultiByte(CP_UTF8,0,object->GetName(),-1,name,sizeof(name),nullptr,nullptr);return name;
}
static void* renderExport(HMODULE module,const char* fragment){
    auto base=(unsigned char*)module;
    auto dos=(IMAGE_DOS_HEADER*)base;auto nt=(IMAGE_NT_HEADERS32*)(base+dos->e_lfanew);
    const auto& entry=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if(!entry.VirtualAddress)return nullptr;
    auto dir=(IMAGE_EXPORT_DIRECTORY*)(base+entry.VirtualAddress);
    auto names=(DWORD*)(base+dir->AddressOfNames);auto ord=(WORD*)(base+dir->AddressOfNameOrdinals);auto fn=(DWORD*)(base+dir->AddressOfFunctions);
    for(DWORD i=0;i<dir->NumberOfNames;++i)if(strncmp((char*)base+names[i],fragment,strlen(fragment))==0)return base+fn[ord[i]];
    return nullptr;
}
static void* canonicalAddress(void* address){auto p=(BYTE*)address;for(int n=0;n<8;++n){MEMORY_BASIC_INFORMATION memory{};
        if(!p||!VirtualQuery(p,&memory,sizeof(memory))||memory.State!=MEM_COMMIT||
           (memory.Protect&(PAGE_GUARD|PAGE_NOACCESS))||!(memory.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY))||
           p+6>(BYTE*)memory.BaseAddress+memory.RegionSize)break;
        if(p[0]==0xe9)p+=5+*(int32_t*)(p+1);
        else if(p[0]==0xff&&p[1]==0x25){auto slot=*(void***)(p+2);MEMORY_BASIC_INFORMATION indirect{};
            if(!VirtualQuery(slot,&indirect,sizeof(indirect))||indirect.State!=MEM_COMMIT||
               (indirect.Protect&(PAGE_NOACCESS|PAGE_GUARD))||(BYTE*)slot+sizeof(void*)>(BYTE*)indirect.BaseAddress+indirect.RegionSize)break;
            p=(BYTE*)*slot;
        }else break;
    }return (void*)p;}
static int windowStackCount(UObject* root){
    if(!root)return -1;
    auto fn=root->FindFunction(FName(TEXT("WindowStackCount"),FNAME_Find));if(!fn)return -1;
    UIntProperty* result=nullptr;
    for(UField* f=fn->Children;f;f=f->Next)if(f->IsA(UProperty::StaticClass())){
        auto p=(UProperty*)f;
        if((p->PropertyFlags&CPF_Parm)&&!(p->PropertyFlags&CPF_ReturnParm))return -1;
        if((p->PropertyFlags&CPF_ReturnParm)&&p->IsA(UIntProperty::StaticClass()))result=(UIntProperty*)p;
    }
    if(!result||result->Offset<0||result->Offset+sizeof(INT)>fn->ParmsSize)return -1;
    std::vector<BYTE> parms(fn->ParmsSize,0);root->ProcessEvent(fn,parms.data());
    return *(INT*)(parms.data()+result->Offset);
}
static bool movementUIReady(APlayerPawn* player){
    if(player->bShowMenu||player->bBehindView||propertyObject(player,TEXT("conPlay")))return false;
    return windowStackCount(propertyObject(player,TEXT("rootWindow")))==0;
}
static float floatProperty(UObject* object,const TCHAR* name){
    auto p=FindField<UFloatProperty>(object->GetClass(),name);
    if(!p||p->Offset<0||p->Offset+sizeof(float)>object->GetClass()->PropertiesSize)return 0;
    return *(float*)((BYTE*)object+p->Offset);
}
static void setBool(UObject* object,const TCHAR* name,bool value){
    auto p=FindField<UBoolProperty>(object->GetClass(),name);
    if(!p||p->Offset<0||p->Offset+sizeof(DWORD)>object->GetClass()->PropertiesSize)return;
    auto& bits=*(DWORD*)((BYTE*)object+p->Offset);if(value)bits|=p->BitMask;else bits&=~p->BitMask;
}
static void executeMenu(GameState* s){
    if(!s->menu.open)return;const auto command=s->menu.items[s->menu.selected].command;s->menu.open=false;
    const bool result=s->viewport->Exec(command.c_str(),*GLog)!=0;
    GLog->Logf(TEXT("[DeusExVR] Control selector command=%s accepted=%d"),command.c_str(),result?1:0);
}
static seated::MoveAxes sampleSense(GameState* s){
    if(!s->senseMovement||!s->vr)return {};
    seated::MoveAxes modern{},legacy{};
    vr::InputAnalogActionData_t data{};vr::InputOriginInfo_t origin{};
    vr::VRActiveActionSet_t set{};set.ulActionSet=s->moveSet;
    const auto update=s->inputActionsReady?vr::VRInput()->UpdateActionState(&set,sizeof(set),1):vr::VRInputError_InvalidHandle;
    const auto analog=update==vr::VRInputError_None?vr::VRInput()->GetAnalogActionData(s->moveAction,&data,sizeof(data),vr::k_ulInvalidInputValueHandle):update;
    const auto originError=data.bActive?vr::VRInput()->GetOriginTrackedDeviceInfo(data.activeOrigin,&origin,sizeof(origin)):vr::VRInputError_InvalidHandle;
    const bool connected=originError==vr::VRInputError_None&&origin.trackedDeviceIndex!=vr::k_unTrackedDeviceIndexInvalid&&s->vr->IsTrackedDeviceConnected(origin.trackedDeviceIndex)&&s->vr->GetTrackedDeviceClass(origin.trackedDeviceIndex)==vr::TrackedDeviceClass_Controller;
    if(connected){modern=seated::stickAxes(data.x,data.y);++s->stickActiveTicks;}
    // Sony's installed legacy profile also exposes its left joystick. Use only
    // a connected left Sense device and a runtime-declared joystick axis.
    const auto left=s->vr->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_LeftHand);
    vr::VRControllerState_t raw{};int axis=-1;char type[128]{};
    if(left!=vr::k_unTrackedDeviceIndexInvalid&&s->vr->IsTrackedDeviceConnected(left)){
        s->vr->GetStringTrackedDeviceProperty(left,vr::Prop_ControllerType_String,type,sizeof(type));
        if(strcmp(type,"playstation_vr2_sense")==0&&s->vr->GetControllerState(left,&raw,sizeof(raw)))
            for(int i=0;i<vr::k_unControllerStateAxisCount;++i)if(s->vr->GetInt32TrackedDeviceProperty(left,static_cast<vr::ETrackedDeviceProperty>(vr::Prop_Axis0Type_Int32+i))==vr::k_eControllerAxis_Joystick){axis=i;legacy=seated::stickAxes(raw.rAxis[i].x,raw.rAxis[i].y);break;}
    }
    const bool fallback=std::abs(modern.forward)+std::abs(modern.right)<.001f&&std::abs(legacy.forward)+std::abs(legacy.right)>.001f;
    if(s->frames%90==0&&s->lastSenseLog!=s->frames){s->lastSenseLog=s->frames;
        GLog->Logf(TEXT("[DeusExVR] Sense raw: update=%d analog=%d active=%d xy=(%.3f,%.3f) originError=%d sourceConnected=%d left=%u axis=%d legacy=(%.3f,%.3f) fallback=%d inputAvailable=%d scene=%d"),(int)update,(int)analog,data.bActive?1:0,data.x,data.y,(int)originError,connected?1:0,left,axis,axis>=0?raw.rAxis[axis].x:0,axis>=0?raw.rAxis[axis].y:0,fallback?1:0,s->vr->IsInputAvailable()?1:0,vr::VRCompositor()->CanRenderScene()?1:0);
    }
    return fallback?legacy:modern;
}
static void controllerKey(GameState* s,EInputKey key,bool down){
    s->viewport->GetOuterUClient()->Engine->InputEvent(s->viewport,key,down?IST_Press:IST_Release,0);
}
static bool callNoArgs(UObject* object,const TCHAR* name){
    if(!object)return false;auto fn=object->FindFunction(FName(name,FNAME_Find));if(!fn)return false;
    for(UField* f=fn->Children;f;f=f->Next)if(f->IsA(UProperty::StaticClass())&&(((UProperty*)f)->PropertyFlags&CPF_Parm))return false;
    std::vector<BYTE> parms(Max(1,(int)fn->ParmsSize),0);object->ProcessEvent(fn,parms.data());return true;
}
static void cycleControllerBelt(GameState* s,bool next){
    auto player=s->viewport->Actor;if(!movementUIReady(player))return;
    // Use the stock wheel behavior, including keyring, tools and pending equips.
    const bool called=callNoArgs(player,next?TEXT("NextBeltItem"):TEXT("PrevBeltItem"));
    GLog->Logf(TEXT("[DeusExVR] Controller belt cycle next=%d called=%d pending=%hs inHand=%hs"),next?1:0,called?1:0,
        objectName(objectProperty(player,TEXT("ClientInHandPending"))).c_str(),objectName(objectProperty(player,TEXT("inHand"))).c_str());
}
static bool setMenuPointer(GameState* s,float u,float v){
    auto root=propertyObject(s->viewport->Actor,TEXT("rootWindow"));if(!root)return false;
    auto width=FindField<UFloatProperty>(root->GetClass(),TEXT("width")),height=FindField<UFloatProperty>(root->GetClass(),TEXT("height"));
    if(!width||!height||width->Offset<0||height->Offset<0||width->Offset+static_cast<INT>(sizeof(float))>root->GetClass()->PropertiesSize||height->Offset+static_cast<INT>(sizeof(float))>root->GetClass()->PropertiesSize)return false;
    const float w=*(float*)((BYTE*)root+width->Offset),h=*(float*)((BYTE*)root+height->Offset);
    if(w<=0||h<=0)return false;
    using SetPointerFn=UBOOL(__thiscall*)(UObject*,FLOAT,FLOAT);
    auto function=(SetPointerFn)renderExport(GetModuleHandleW(L"Extension.dll"),"?SetMousePosition@XRootWindow@@");
    if(!function)return false;function(root,u*w,v*h);++s->menuPointerUpdates;return true;
}
static bool connectedDigital(vr::VRActionHandle_t action){
    if(action==vr::k_ulInvalidActionHandle)return false;
    vr::InputDigitalActionData_t data{};vr::InputOriginInfo_t origin{};
    return vr::VRInput()->GetDigitalActionData(action,&data,sizeof(data),vr::k_ulInvalidInputValueHandle)==vr::VRInputError_None&&data.bActive&&data.bState&&
        vr::VRInput()->GetOriginTrackedDeviceInfo(data.activeOrigin,&origin,sizeof(origin))==vr::VRInputError_None&&origin.trackedDeviceIndex!=vr::k_unTrackedDeviceIndexInvalid&&
        vr::VRSystem()->IsTrackedDeviceConnected(origin.trackedDeviceIndex)&&vr::VRSystem()->GetTrackedDeviceClass(origin.trackedDeviceIndex)==vr::TrackedDeviceClass_Controller;
}
// The third-person conversation window sits outside the game's window stack.
static UObject* conversationWindow(APlayerPawn* player){
    auto talk=propertyObject(player,TEXT("conPlay"));return talk?propertyObject(talk,TEXT("conWinThird")):nullptr;
}
static bool conversationChoices(APlayerPawn* player){
    auto window=conversationWindow(player);auto count=window?FindField<UIntProperty>(window->GetClass(),TEXT("numChoices")):nullptr;
    return count&&count->Offset>=0&&count->Offset+(INT)sizeof(INT)<=window->GetClass()->PropertiesSize&&*(INT*)((BYTE*)window+count->Offset)>0;
}
static void conversationControls(GameState* s,const bool* held,bool available){
    auto player=s->viewport->Actor;if(!conversationWindow(player)){s->choiceArmed=false;return;}
    const auto key=[&](EInputKey k){controllerKey(s,k,true);controllerKey(s,k,false);};
    const auto pressed=[&](int i){return held[i]&&!s->buttonHeld[i];};
    // Jump advances the conversation, like Enter on the keyboard.
    if(!conversationChoices(player)){s->choiceArmed=false;if(pressed(6))key(IK_Enter);return;}
    vr::InputAnalogActionData_t axis{};vr::InputOriginInfo_t origin{};
    if(available&&vr::VRInput()->GetAnalogActionData(s->menuAxis,&axis,sizeof(axis),vr::k_ulInvalidInputValueHandle)==vr::VRInputError_None&&axis.bActive&&
       vr::VRInput()->GetOriginTrackedDeviceInfo(axis.activeOrigin,&origin,sizeof(origin))==vr::VRInputError_None&&origin.trackedDeviceIndex!=vr::k_unTrackedDeviceIndexInvalid&&s->vr->IsTrackedDeviceConnected(origin.trackedDeviceIndex))
        if(const int step=seated::stickStep(s->choiceArmed,axis.x,axis.y)){key(step>0?IK_Up:IK_Down);s->stickChoice=true;s->choiceHeld=false;}
    // Fire takes the choice highlighted with the stick, not the one under the pointer.
    const bool fire=s->stickChoice&&pressed(1);
    if(fire||pressed(6)||pressed(7)){if(fire)s->consumeFire=true;s->stickChoice=false;key(IK_Enter);}
}
static void stopControllerAim(GameState* s){
    // Release the hand without resetting the pawn aim or rotating the view.
    s->controllerAim=false;s->pointerPawn=nullptr;
}
static bool scopeVisible(APlayerPawn* player){
    auto root=propertyObject(player,TEXT("rootWindow"));auto view=root?propertyObject(root,TEXT("scopeView")):nullptr;if(!view)return false;
    auto p=FindField<UBoolProperty>(view->GetClass(),TEXT("bViewVisible"));
    return p&&p->Offset>=0&&p->Offset+(INT)sizeof(DWORD)<=view->GetClass()->PropertiesSize&&(*(DWORD*)((BYTE*)view+p->Offset)&p->BitMask)!=0;
}
static void applyWorldPointer(GameState* s,const vr::HmdMatrix34_t& hand){
    auto player=s->viewport->Actor;if(!s->currentLevel||!s->anchor.ready||!movementUIReady(player))return;
    if(s->controllerAim&&s->pointerPawn!=player){s->controllerAim=false;s->pointerPawn=nullptr;}
    if(!s->independentAim||s->viewPawn!=player){
        s->controllerViewBase=s->haveCamera?s->gameRotation:player->ViewRotation;
        s->lastAimRotation=player->ViewRotation;s->viewPawn=player;s->independentAim=true;
    }
    s->pointerPawn=player;s->controllerAim=true;
    const FCoords axes=GMath.UnitCoords/s->controllerViewBase;
    const seated::Camera body{plain(s->gameLocation),plain(axes.XAxis),plain(axes.YAxis),plain(axes.ZAxis)};
    const auto handOrigin=body.origin+body.worldDirection(seated::unrealDirection(s->anchor.direction(col(hand,3)-s->anchor.position)))*48.f;
    const auto handDirection=body.worldDirection(seated::unrealDirection(s->anchor.direction(col(hand,2)*-1.f)));
    if(s->scopeZoom>1.f){
        // Distance correction from hand to eye would jump between near and far
        // surfaces. Magnified, follow the hand direction alone and steady it.
        const FRotator wanted=engine(handDirection).Rotation();
        player->ViewRotation.Yaw+=seated::steadyAim(player->ViewRotation.Yaw,wanted.Yaw,s->aimDelta);
        player->ViewRotation.Pitch+=seated::steadyAim(player->ViewRotation.Pitch,wanted.Pitch,s->aimDelta);
        player->aMouseX=player->aMouseY=player->aBaseX=player->aTurn=player->aLookUp=0;++s->worldPointerUpdates;return;
    }
    FVector start=engine(handOrigin),target=start+engine(handDirection)*8192.f;FCheckResult hit(1.f);
    s->currentLevel->SingleLineCheck(hit,player,target,start,TRACE_ProjTargets);if(hit.Time<1.f)target=hit.Location;
    auto held=objectProperty(player,TEXT("inHand"));const bool weapon=held&&held->IsA(AWeapon::StaticClass());
    const FVector origin=player->Location+FVector(0,0,weapon?player->EyeHeight:player->BaseEyeHeight);
    if((target-origin).SizeSquared()>1.f)player->ViewRotation=(target-origin).Rotation();
    player->aMouseX=player->aMouseY=player->aBaseX=player->aTurn=player->aLookUp=0;
    ++s->worldPointerUpdates;
}
static float controllerPointerPitch(GameState* s,vr::TrackedDeviceIndex_t index){
    if(!s->pointerPitchAuto)return s->pointerPitch;
    // SteamVR's Touch models put openxr_aim 39.4 degrees below the raw pose.
    // Other controllers keep their raw pointing direction.
    char type[128]{};s->vr->GetStringTrackedDeviceProperty(index,vr::Prop_ControllerType_String,type,sizeof(type));
    return strcmp(type,"oculus_touch")==0?39.4f:0.f;
}
static void updateControllerPointer(GameState* s,bool available){
    if(!available){stopControllerAim(s);s->pointerHand=-1;s->gripHeld[0]=s->gripHeld[1]=false;return;}
    bool grip[]={connectedDigital(s->pointerActions[0]),connectedDigital(s->pointerActions[1])};
    s->pointerHand=seated::selectedPointer(s->pointerHand,grip,s->gripHeld);
    memcpy(s->gripHeld,grip,sizeof(grip));
    if(s->menu.open){stopControllerAim(s);return;}
    if(s->pointerHand<0){stopControllerAim(s);return;}
    const auto role=s->pointerHand==0?vr::TrackedControllerRole_LeftHand:vr::TrackedControllerRole_RightHand;
    const auto index=s->vr->GetTrackedDeviceIndexForControllerRole(role);if(index==vr::k_unTrackedDeviceIndexInvalid){stopControllerAim(s);return;}
    vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount]{};s->vr->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding,0,poses,vr::k_unMaxTrackedDeviceCount);
    if(!poses[0].bPoseIsValid||!poses[index].bPoseIsValid||!poses[index].bDeviceIsConnected){stopControllerAim(s);return;}
    auto hand=poses[index].mDeviceToAbsoluteTracking;
    const auto aimBack=seated::pointerBack(col(hand,1),col(hand,2),controllerPointerPitch(s,index));
    hand.m[0][2]=aimBack.x;hand.m[1][2]=aimBack.y;hand.m[2][2]=aimBack.z;
    auto root=propertyObject(s->viewport->Actor,TEXT("rootWindow"));
    const bool window=windowStackCount(root)>0,choosing=!window&&conversationChoices(s->viewport->Actor);
    if(!choosing)s->stickChoice=false;
    if(window||choosing){
        stopControllerAim(s);const auto& head=poses[0].mDeviceToAbsoluteTracking;
        const auto delta=col(hand,3)-col(head,3),direction=col(hand,2)*-1.f;
        const seated::Vec3 origin{seated::dot(delta,col(head,0)),seated::dot(delta,col(head,1)),seated::dot(delta,col(head,2))};
        const seated::Vec3 forward{seated::dot(direction,col(head,0)),seated::dot(direction,col(head,1)),seated::dot(direction,col(head,2))};
        const auto hit=seated::intersectHud(origin,forward,s->hudDistance/48.f,s->hudWidth/48.f,s->hudWidth*s->height/s->width/48.f,choosing?s->hudDownDegrees:s->menuDownDegrees);
        if(!hit.hit)return;
        if(s->stickChoice){
            if(!s->choiceHeld){s->choiceHeld=true;s->choiceU=hit.u;s->choiceV=hit.v;}
            if(std::abs(hit.u-s->choiceU)<.05f&&std::abs(hit.v-s->choiceV)<.05f)return;
            s->stickChoice=false;
        }
        setMenuPointer(s,hit.u,hit.v);
    }else if(movementUIReady(s->viewport->Actor))applyWorldPointer(s,hand);
    else stopControllerAim(s);
}
static void applySmoothTurn(GameState* s,float axis,float delta){
    // ReadInput can run more than once per frame; turn at most once.
    auto player=s->viewport->Actor;if(s->turnSpeed<=0||s->turnFrame==s->frames||!movementUIReady(player))return;
    const int turn=seated::smoothTurn(axis,delta,s->turnSpeed);if(!turn)return;
    s->turnFrame=s->frames;player->ViewRotation.Yaw+=turn;
    // Keep the view and the hand ray turning with the body.
    if(s->controllerAim)s->controllerViewBase.Yaw+=turn;
}
static void setDownCarried(GameState* s,APlayerPawn* player,AActor* carried){
    // The stock drop always throws. Reuse its placement and collision checks,
    // cancel the throw, then lower the object until it meets a surface.
    if(!callNoArgs(player,TEXT("DropDecoration"))||objectProperty(player,TEXT("CarriedDecoration")))return;
    carried->Velocity=FVector(0,0,0);
    const float drop=carried->Location.Z-carried->CollisionHeight-(player->Location.Z-player->CollisionHeight)-1.f;
    if(drop>0&&player->XLevel){FCheckResult hit(1.f);player->XLevel->MoveActor(carried,FVector(0,0,-drop),carried->Rotation,hit);}
    GLog->Log(TEXT("[DeusExVR] Carried object set down"));
}
static int numberProperty(UObject* object,const TCHAR* name){
    auto cls=object->GetClass();
    if(auto p=FindField<UIntProperty>(cls,name))return p->Offset>=0&&p->Offset+(INT)sizeof(INT)<=cls->PropertiesSize?*(INT*)((BYTE*)object+p->Offset):0;
    if(auto p=FindField<UByteProperty>(cls,name))return p->Offset>=0&&p->Offset<cls->PropertiesSize?*((BYTE*)object+p->Offset):0;
    return 0;
}
static bool boolProperty(UObject* object,const TCHAR* name){
    auto cls=object->GetClass();auto p=FindField<UBoolProperty>(cls,name);
    return p&&p->Offset>=0&&p->Offset+(INT)sizeof(DWORD)<=cls->PropertiesSize&&(*(DWORD*)((BYTE*)object+p->Offset)&p->BitMask)!=0;
}
static bool filterCarriedUse(GameState* s,APlayerPawn* player,bool pressed,bool blocked){
    const bool edge=pressed&&!s->usePressed;s->usePressed=pressed;
    if(!s->questControls){s->useSwallow=s->dropPending=false;return pressed;}
    if(!pressed)s->useSwallow=false;
    AActor* carried=!blocked&&movementUIReady(player)?objectProperty(player,TEXT("CarriedDecoration")):nullptr;
    if(!carried)s->dropPending=false;
    if(s->dropPending){
        if(edge){s->dropPending=false;s->useSwallow=true;setDownCarried(s,player,carried);}
        else if(GetTickCount()-s->dropTime>=350){s->dropPending=false;controllerKey(s,IK_RightMouse,true);controllerKey(s,IK_RightMouse,false);}
        return false;
    }
    // With a gun out and no target, Use reloads instead of putting it away.
    // Melee weapons and grenades keep the stock behavior.
    if(edge&&!blocked&&!carried&&movementUIReady(player)&&!objectProperty(player,TEXT("FrobTarget"))){
        auto gun=objectProperty(player,TEXT("inHand"));
        if(gun&&gun->IsA(AWeapon::StaticClass())&&!boolProperty(gun,TEXT("bHandToHand"))&&numberProperty(gun,TEXT("ReloadCount"))>0){
            s->useSwallow=true;
            // ClipCount is the number of rounds used. A full weapon needs no reload.
            if(numberProperty(gun,TEXT("ClipCount"))>0)s->viewport->Exec(TEXT("ReloadWeapon"),*GLog);
        }
    }
    // With a target highlighted, Use acts on it instead of throwing.
    if(edge&&carried&&!objectProperty(player,TEXT("FrobTarget"))){s->dropPending=s->useSwallow=true;s->dropTime=GetTickCount();}
    return pressed&&!s->useSwallow;
}
// Finds the chosen augmentation (step 0), or the next (1) or previous (-1) one the player can switch.
static UObject* chooseAugmentation(GameState* s,int step){
    auto manager=propertyObject(s->viewport->Actor,TEXT("AugmentationSystem"));if(!manager)return nullptr;
    UObject* slots[10]{};int guard=0;
    for(auto aug=propertyObject(manager,TEXT("FirstAug"));aug&&guard<64;aug=propertyObject(aug,TEXT("next")),++guard){
        const int key=numberProperty(aug,TEXT("HotKeyNum"))-3;
        if(key>=0&&key<10&&boolProperty(aug,TEXT("bHasIt"))&&!boolProperty(aug,TEXT("bAlwaysActive")))slots[key]=aug;
    }
    if(!step&&s->augKey>=0&&slots[s->augKey])return slots[s->augKey];
    const int from=s->augKey>=0?s->augKey:step<0?10:-1;
    for(int i=1;i<=10;++i){const int key=(from+(step<0?-i:i)+20)%10;if(slots[key]){s->augKey=key;return slots[key];}}
    return nullptr;
}
static void switchAugmentation(GameState* s){
    if(!chooseAugmentation(s,0)){s->viewport->Actor->eventClientMessage(TEXT("No augmentations to switch on"),NAME_None,0);return;}
    TCHAR command[40];swprintf_s(command,L"ActivateAugmentation %d",s->augKey);s->viewport->Exec(command,*GLog);
}
static void selectAugmentation(GameState* s,int step){
    auto player=s->viewport->Actor;auto aug=chooseAugmentation(s,step);
    if(!aug){player->eventClientMessage(TEXT("No augmentations to switch on"),NAME_None,0);return;}
    auto name=FindField<UStrProperty>(aug->GetClass(),TEXT("AugmentationName"));
    const TCHAR* label=name&&name->Offset>=0&&name->Offset+(INT)sizeof(FString)<=aug->GetClass()->PropertiesSize?**(FString*)((BYTE*)aug+name->Offset):TEXT("Augmentation");
    TCHAR message[160];_snwprintf_s(message,_TRUNCATE,L"Selected: %s (%s)",label,boolProperty(aug,TEXT("bIsActive"))?L"on":L"off");
    player->eventClientMessage(message,NAME_None,0);
}
static UObject* topWindow(APlayerPawn* player){
    auto root=propertyObject(player,TEXT("rootWindow"));const int count=windowStackCount(root);if(count<=0)return nullptr;
    auto stack=FindField<UObjectProperty>(root->GetClass(),TEXT("winStack"));
    if(!stack||count>stack->ArrayDim||stack->ElementSize!=sizeof(UObject*)||stack->Offset<0||stack->Offset+stack->ArrayDim*stack->ElementSize>root->GetClass()->PropertiesSize)return nullptr;
    return ((UObject**)((BYTE*)root+stack->Offset))[count-1];
}
// Presses the neighboring tab button of the inventory, skills, goals and similar screens.
static void switchTab(GameState* s,int step){
    auto screen=topWindow(s->viewport->Actor);auto bar=screen?propertyObject(screen,TEXT("winNavBar")):nullptr;if(!bar)return;
    // In on-screen order, from the left.
    static const TCHAR* const tabs[][2]={{TEXT("PersonaScreenInventory"),TEXT("btnInventory")},{TEXT("PersonaScreenHealth"),TEXT("btnHealth")},
        {TEXT("PersonaScreenAugmentations"),TEXT("btnAugs")},{TEXT("PersonaScreenSkills"),TEXT("btnSkills")},{TEXT("PersonaScreenGoals"),TEXT("btnGoals")},
        {TEXT("PersonaScreenConversations"),TEXT("btnCons")},{TEXT("PersonaScreenImages"),TEXT("btnImages")},{TEXT("PersonaScreenLogs"),TEXT("btnLogs")}};
    for(int i=0;i<8;++i)if(_wcsicmp(screen->GetClass()->GetName(),tabs[i][0])==0){
        if(auto button=propertyObject(bar,tabs[(i+step+8)%8][1]))diagnosticObjectCall(bar,TEXT("ButtonActivated"),button);
        return;
    }
}
static void useRightStick(GameState* s,float x,float y,float delta){
    if(s->menu.open){s->menu.move(x,y);return;}
    if(windowStackCount(propertyObject(s->viewport->Actor,TEXT("rootWindow")))>0){
        if(s->questControls)if(const int step=seated::stickStep(s->tabArmed,y,x))switchTab(s,step);
        return;
    }
    s->tabArmed=false;
    // While choosing an augmentation, the stick does not turn the view.
    if(!s->augPress.active||!s->augPress.held)applySmoothTurn(s,x,delta);
    if(!movementUIReady(s->viewport->Actor))return;
    if(s->augPress.active){
        if(const int step=seated::stickStep(s->beltArmed,x,y)){s->augPress.held=true;selectAugmentation(s,step);}
    }else if(s->questControls&&s->beltPush>0){
        if(const int step=seated::stickStep(s->beltArmed,x,y,s->beltPush,.35f))cycleControllerBelt(s,step>0);
    }else if(std::abs(y)<.35f)s->beltArmed=true;
}
static void updateQuestControls(GameState* s){
    if(s->questSetting>=0||!s->vr){s->questControls=seated::questControls(s->questSetting,nullptr);return;}
    // Keep the last answer while both controllers are asleep.
    bool connected=false,quest=false;
    for(const auto role:{vr::TrackedControllerRole_LeftHand,vr::TrackedControllerRole_RightHand}){
        const auto index=s->vr->GetTrackedDeviceIndexForControllerRole(role);
        if(index==vr::k_unTrackedDeviceIndexInvalid||!s->vr->IsTrackedDeviceConnected(index))continue;
        char type[128]{};s->vr->GetStringTrackedDeviceProperty(index,vr::Prop_ControllerType_String,type,sizeof(type));
        connected=true;quest=quest||seated::questControls(-1,type);
    }
    if(!connected||quest==s->questControls)return;
    s->questControls=quest;GLog->Logf(TEXT("[DeusExVR] Quest controls=%d"),quest?1:0);
}
static bool wantsRightStick(GameState* s){
    return s->menu.open||s->turnSpeed>0||s->questControls;
}
static void sampleControllerButtons(GameState* s,float delta){
    const bool available=s->vr&&s->tracking&&s->inputActionsReady&&s->vr->IsInputAvailable()&&vr::VRCompositor()->CanRenderScene();
    bool held[16]{};
    auto player=s->viewport->Actor;
    if(s->simLoadSlot>=0&&s->frames>240&&s->currentLevel&&movementUIReady(player)){
        auto basis=seated::headOrientation(25,0,0);vr::HmdMatrix34_t hand{};const seated::Vec3 columns[]={basis.right,basis.up,basis.back,{.2f,-.3f,-.4f}};
        for(int c=0;c<4;++c){hand.m[0][c]=columns[c].x;hand.m[1][c]=columns[c].y;hand.m[2][c]=columns[c].z;}applyWorldPointer(s,hand);
    }
    if(s->controlsPawn!=player){s->controlsPawn=player;s->crouchToggle=s->walkToggle=false;s->menu.open=false;s->duckInjected=s->walkInjected=s->dropPending=s->menuPending=s->gripWindow=false;}
    const bool wasMenu=s->menu.open;
    if(!movementUIReady(player)||(s->vr&&!available))s->menu.open=false;
    s->scopeZoom=movementUIReady(player)&&scopeVisible(player)?seated::scopeZoom(player->FovAngle):1.f;
    updateQuestControls(s);
    if(s->vr)updateControllerPointer(s,available);
    if(available)for(int i=0;i<16;++i)held[i]=connectedDigital(s->buttonActions[i]);
    if(s->simButtons&&s->simSetup&&_wcsicmp(s->levelName,s->startMap)==0){
        const DWORD now=GetTickCount();
        const bool newTick=s->simButtonFrame!=s->frames&&now-s->simButtonTime>=20;
        s->simButtonFrame=s->frames;
        if(newTick){s->simButtonTime=now;++s->simButtonTick;}
        const int t=s->simButtonTick;
        if(t==140)GLog->Logf(TEXT("[DeusExVR] Synthetic menu pointer update=%d"),setMenuPointer(s,.5f,.5f)?1:0);
        held[1]=t>=60&&t<90;held[3]=t==120;held[2]=t==160;held[4]=t==200||t==260;
        held[8]=t==320;held[9]=t==350;held[5]=t==400||t==430;held[6]=t==480;
        if((t>=540&&t<580)||(t>=640&&t<660)){auto basis=seated::headOrientation(t<600?25.f:-15.f,0,0);vr::HmdMatrix34_t hand{};const seated::Vec3 columns[]={basis.right,basis.up,basis.back,{.2f,-.3f,-.4f}};
            for(int c=0;c<4;++c){hand.m[0][c]=columns[c].x;hand.m[1][c]=columns[c].y;hand.m[2][c]=columns[c].z;}applyWorldPointer(s,hand);}
        if(t==580||t==660)stopControllerAim(s);
        if(t==610&&newTick)s->viewport->Actor->ViewRotation.Yaw+=1820;
        held[7]=t==700||t==740;held[2]=held[2]||t==780;
        if(t==720&&s->menu.open)s->menu.move(0,-1);
        if(t==730&&s->menu.open){s->menu.selected=4;s->menu.dirty=true;}
        if(t==840){GLog->Log(TEXT("[DeusExVR] Synthetic controller button test complete"));appRequestExit(0);}
    }
    if(available&&wantsRightStick(s)){vr::InputAnalogActionData_t axis{};vr::InputOriginInfo_t origin{};
        if(vr::VRInput()->GetAnalogActionData(s->menuAxis,&axis,sizeof(axis),vr::k_ulInvalidInputValueHandle)==vr::VRInputError_None&&axis.bActive&&
           vr::VRInput()->GetOriginTrackedDeviceInfo(axis.activeOrigin,&origin,sizeof(origin))==vr::VRInputError_None&&origin.trackedDeviceIndex!=vr::k_unTrackedDeviceIndexInvalid&&s->vr->IsTrackedDeviceConnected(origin.trackedDeviceIndex)){
            useRightStick(s,axis.x,axis.y,delta);}}
    if(s->menu.open||!movementUIReady(player))s->beltArmed=false;
    for(int i=0;i<16;++i)if(held[i]&&!s->buttonHeld[i]){
        ++s->buttonPresses;GLog->Logf(TEXT("[DeusExVR] Controller button press=%d total=%I64u"),i,s->buttonPresses);
        if((i==2||i==12)&&wasMenu){s->menu.open=false;continue;}
        if(i==8||i==9){s->recenterRequested=true;continue;}
        if(i==7){if(s->menu.open)executeMenu(s);else if(movementUIReady(player)){s->menu.open=true;s->menu.dirty=true;stopControllerAim(s);}continue;}
        if(s->menu.open)continue;
        if(i==2||i==3||i==13){const auto key=i==2?IK_Escape:i==3?IK_I:IK_G;controllerKey(s,key,true);controllerKey(s,key,false);}
        if(i==4)cycleControllerBelt(s,true);
        if(i==5&&movementUIReady(player)){s->crouchToggle=!s->crouchToggle;
            setBool(player,TEXT("bCrouchOn"),s->crouchToggle);setBool(player,TEXT("bWasCrouchOn"),s->crouchToggle);}
        if(i==6&&movementUIReady(player)){controllerKey(s,IK_Space,true);controllerKey(s,IK_Space,false);}
        if((i==10||i==11)&&movementUIReady(player)&&seated::doubleTap(s->tapTime[i-10],GetTickCount())){
            if(i==10)s->viewport->Exec(TEXT("ToggleScope"),*GLog);
            else{s->walkToggle=!s->walkToggle;player->eventClientMessage(s->walkToggle?TEXT("Walk toggle on"):TEXT("Walk toggle off"),NAME_None,0);}
        }
        if(i==12){
            const bool window=windowStackCount(propertyObject(player,TEXT("rootWindow")))>0;
            if(window){s->menuPending=false;controllerKey(s,IK_Escape,true);controllerKey(s,IK_Escape,false);}
            else if(movementUIReady(player)){s->menuPending=true;s->menuTime=GetTickCount();}
        }
    }
    const bool pressReady=!wasMenu&&!s->menu.open&&movementUIReady(player)&&(!s->vr||available);
    if(const int press=seated::tapHold(s->ammoPress,held[14],pressReady,GetTickCount()))s->viewport->Exec(press==1?TEXT("SwitchAmmo"):TEXT("ToggleLaser"),*GLog);
    if(const int press=seated::tapHold(s->augPress,held[15],pressReady,GetTickCount())){if(press==1)switchAugmentation(s);else selectAugmentation(s,0);}
    if(s->menuPending&&(!held[12]||s->menu.open||!movementUIReady(player)))s->menuPending=false;
    if(s->menuPending&&GetTickCount()-s->menuTime>=100){
        s->menuPending=false;controllerKey(s,IK_I,true);controllerKey(s,IK_I,false);
        s->gripWindow=windowStackCount(propertyObject(player,TEXT("rootWindow")))>0;s->gripCloses=0;
    }else if(s->gripWindow){
        // Letting go closes it, one window per frame in case a message box is on top.
        if(windowStackCount(propertyObject(player,TEXT("rootWindow")))<=0||s->gripCloses>=5)s->gripWindow=false;
        else if(!held[12]){++s->gripCloses;controllerKey(s,IK_Escape,true);controllerKey(s,IK_Escape,false);}
    }
    if(wasMenu&&held[1]&&!s->buttonHeld[1]){executeMenu(s);s->consumeFire=true;}
    conversationControls(s,held,available);
    if(!held[1])s->consumeFire=false;
    const bool blocked=wasMenu||s->menu.open;
    // Use the game's event path, including normal mouse release/held-fire logic.
    // This generates no desktop or other-application input.
    const bool wasFire=s->fireInjected;
    const bool leftPointerClick=windowStackCount(propertyObject(s->viewport->Actor,TEXT("rootWindow")))>0&&s->pointerHand==0;
    const bool use=filterCarriedUse(s,s->viewport->Actor,!blocked&&held[0]&&!leftPointerClick,blocked),fire=!blocked&&!s->consumeFire&&(held[1]||(leftPointerClick&&held[0]));
    if(use!=s->useInjected){controllerKey(s,IK_RightMouse,use);s->useInjected=use;}
    if(fire!=s->fireInjected){controllerKey(s,IK_LeftMouse,fire);s->fireInjected=fire;}
    // Controller events do not populate WinDrv's physical held-key table.
    // Supply the stock held-fire input after ReadInput clears input buttons.
    if(fire&&movementUIReady(s->viewport->Actor))s->viewport->Actor->bFire=1;
    else if(wasFire)s->viewport->Actor->bFire=0;
    const bool wasDuck=s->duckInjected,duck=s->crouchToggle&&movementUIReady(s->viewport->Actor);
    s->duckInjected=duck;
    if(duck)s->viewport->Actor->bDuck=1;else if(wasDuck)s->viewport->Actor->bDuck=0;
    // Hold the stock run/walk input. The native ToggleWalk command would instead
    // invert crouched movement, making it fast and loud.
    const bool wasWalk=s->walkInjected,walk=s->walkToggle&&movementUIReady(s->viewport->Actor);
    s->walkInjected=walk;
    if(walk)s->viewport->Actor->bRun=1;else if(wasWalk)s->viewport->Actor->bRun=0;
    memcpy(s->buttonHeld,held,sizeof(held));
    const int t=s->simButtonTick;
    if(s->simButtons&&(t==80||t==110||t==140||t==180||t==230||t==290||t==340||t==370||t==420||t==450||t==485||t==560||t==579||t==600||t==620||t==650||t==680||t==710||t==735||t==760||t==800)){
        auto p=s->viewport->Actor;
        fprintf(s->buttonAudit,"%d,%d,%d,%s,%llu,%d,%.3f,%d,%.6f,%.6f,%d,%d,%d\n",t,p->bFire,movementUIReady(p)?1:0,objectName(objectProperty(p,TEXT("inHand"))).c_str(),static_cast<unsigned long long>(s->buttonPresses),p->bDuck,p->Velocity.Z,p->ViewRotation.Yaw,s->headCamera.forward.x,s->headCamera.forward.y,s->controllerAim?1:0,s->menu.open?1:0,s->menu.selected);fflush(s->buttonAudit);
    }
}
static void __fastcall readInputHook(UInput* input,void*,FLOAT delta,FOutputDevice& output){
    auto s=active;if(!s)return;s->readInput(input,delta,output);++s->inputHookCalls;s->aimDelta=delta;
    // The engine pumps input during LoadMap/garbage collection. Old pawn UI
    // and level objects can already be destroyed even while the viewport still
    // references them. Never reflect or ray-trace through that transition.
    if(s->loading||s->inputWaitingForWorld||GIsSlowTask){
        s->controllerAim=s->independentAim=false;s->pointerPawn=s->viewPawn=s->controlsPawn=nullptr;
        s->currentLevel=nullptr;s->haveCamera=s->haveEyeViews=false;s->headLeanActive=s->leanCompensate=false;
        s->menu.open=false;s->crouchToggle=s->walkToggle=false;s->fireInjected=s->useInjected=s->duckInjected=s->walkInjected=s->dropPending=false;s->consumeFire=true;
        memset(s->buttonHeld,0,sizeof(s->buttonHeld));return;
    }
    const auto controller=delta!=0?sampleSense(s):seated::MoveAxes{};
    if(delta!=0&&(s->vr||s->simButtons))sampleControllerButtons(s,delta);
    auto player=s->viewport->Actor;
    const HWND window=(HWND)s->viewport->GetWindow(),foreground=GetForegroundWindow();
    if(s->frames%300==0&&s->inputDiagnosticFrame!=s->frames){s->inputDiagnosticFrame=s->frames;
        auto root=player?propertyObject(player,TEXT("rootWindow")):nullptr;
        GLog->Logf(TEXT("[DeusExVR] Input gate delta=%.6f focused=%d tracking=%d menu=%d behind=%d root=%hs uiReady=%d"),delta,
            (foreground==window||foreground==GetAncestor(window,GA_ROOT))?1:0,s->tracking?1:0,player?player->bShowMenu:0,player?player->bBehindView:0,objectName(root).c_str(),player&&movementUIReady(player)?1:0);
    }
    // VR input belongs to SteamVR's focused scene, which can differ from the
    // foreground desktop app. The explicit synthetic test drives no OS keys.
    const bool desktopFocused=foreground==window||foreground==GetAncestor(window,GA_ROOT);
    if(s->menu.open){player->aBaseY=player->aStrafe=player->aExtra0=0;return;}
    if(!player||!s->tracking||!s->anchor.ready||delta<=0||delta>.25f||
       (s->desktopSimulation&&!s->simMovement&&!s->simLean&&!desktopFocused)||!movementUIReady(player))return;
    if(s->vr&&(!s->vr->IsInputAvailable()||!vr::VRCompositor()->CanRenderScene()))return;
    seated::MoveAxes stick=controller;
    if(s->simLean&&s->currentLevel&&_wcsicmp(s->levelName,s->startMap)==0){
        s->leanElapsed+=delta;
        if(s->leanElapsed>=2.f){const int phase=Min(5,(int)((s->leanElapsed-2.f)/1.5f));
            if(phase!=s->leanPhase){
                if(s->leanPhase>=0){fprintf(s->leanAudit,"%d,%.4f,%.4f,%.4f,%.4f,%.5f\n",s->leanPhase,s->leanTarget,floatProperty(player,TEXT("curLeanDist")),player->Location.Y-s->leanStart.Y,s->headCamera.origin.y-s->leanStart.Y,s->headCamera.up.y);fflush(s->leanAudit);}
                s->leanPhase=phase;if(phase==0)s->leanStart=player->Location;
                if(phase==5){GLog->Log(TEXT("[DeusExVR] Synthetic head lean complete"));appRequestExit(0);}
            }
            s->simPosition=phase==1?seated::Vec3{.18f,0,0}:seated::Vec3{};s->simRoll=phase==3?-20.f:0.f;simulationPose(s);
        }
    }
    if(s->simMovement&&s->currentLevel&&_wcsicmp(s->levelName,s->startMap)==0){
        s->movementElapsed+=delta;
        if(s->movementElapsed>=2.f){
            const float testTime=s->movementElapsed-2.f;
            const int phase=Min(3,static_cast<int>(testTime/.8f));
            if(phase!=s->movementPhase){
                if(s->movementPhase>=0){const auto moved=player->Location-s->movementStart;
                    fprintf(s->movementAudit,"%d,%.6f,%.6f,%.6f,%d\n",s->movementPhase,moved.X,moved.Y,moved.Z,player->ViewRotation==s->movementAim?0:1);fflush(s->movementAudit);
                }
                s->movementPhase=phase;s->movementStart=player->Location;s->movementAim=player->ViewRotation;
                if(phase==3){stopControllerAim(s);GLog->Log(TEXT("[DeusExVR] Synthetic movement diagnostic complete"));appRequestExit(0);}
            }
            if(phase<3){s->simYaw=phase==1?90.f:0.f;simulationPose(s);
                if(phase==2){auto basis=seated::headOrientation(25,0,0);vr::HmdMatrix34_t hand{};const seated::Vec3 columns[]={basis.right,basis.up,basis.back,{.2f,-.3f,-.4f}};
                    for(int c=0;c<4;++c){hand.m[0][c]=columns[c].x;hand.m[1][c]=columns[c].y;hand.m[2][c]=columns[c].z;}applyWorldPointer(s,hand);}
                const float elapsed=testTime-phase*.8f,begin=phase==2?.15f:0.f;
                if(elapsed>=begin&&elapsed<begin+.08f)stick.forward=1.f;
            }
        }
    }
    // The supported engine applies 20/DeltaSeconds after held Axis commands.
    // Stock Speed=300 bindings therefore reach PlayerInput at magnitude 6000.
    // This hook runs after that normalization; rotate only translation axes.
    constexpr float fullMovementAxis=300.f*20.f;
    float forward=(s->simMovement?0.f:player->aBaseY)+stick.forward*fullMovementAxis;
    float right=(s->simMovement?0.f:player->aStrafe)+stick.right*fullMovementAxis;
    if(s->headRelativeMovement){
        auto heading=seated::unrealDirection(s->anchor.direction(col(s->pose.mDeviceToAbsoluteTracking,2)))*-1.f;
        {
            const FCoords camera=GMath.UnitCoords/(s->independentAim&&s->viewPawn==player?s->controllerViewBase:player->ViewRotation),body=GMath.UnitCoords/FRotator(0,player->Rotation.Yaw,0);
            const seated::Camera view{{},plain(camera.XAxis),plain(camera.YAxis),plain(camera.ZAxis)};
            const auto world=view.worldDirection(heading);heading={seated::dot(world,plain(body.XAxis)),seated::dot(world,plain(body.YAxis)),0};
        }
        const auto moved=seated::headRelativeMove(forward,right,heading);forward=moved.forward;right=moved.right;
    }
    player->aBaseY=forward;player->aStrafe=right;
    if(s->headLean){
        const auto physical=s->anchor.direction(col(s->pose.mDeviceToAbsoluteTracking,3)-s->anchor.position);
        const auto up=s->anchor.direction(col(s->pose.mDeviceToAbsoluteTracking,1));
        const float tilt=atan2f(up.x,up.y)*180.f/3.14159265f;
        const float lateral=fabsf(physical.x)>s->leanDeadzone?physical.x*48.f:0;
        const float tilted=fabsf(tilt)>s->leanTiltDeadzone?(tilt-(tilt>0?s->leanTiltDeadzone:-s->leanTiltDeadzone))*.75f:0;
        s->leanTarget=Max(-s->leanMax,Min(s->leanMax,fabsf(lateral)>=fabsf(tilted)?lateral:tilted));
        const float current=floatProperty(player,TEXT("curLeanDist"));
        if(fabsf(s->leanTarget)>.01f){s->headLeanActive=true;s->leanCompensate=fabsf(lateral)>=fabsf(tilted);
            float axis=Max(-1.f,Min(1.f,(s->leanTarget-current)/(80.f*delta)));
            if(fabsf(axis)<.0001f)axis=.0001f;player->aExtra0=axis;
        }else if(fabsf(current)<.01f){s->headLeanActive=false;s->leanCompensate=false;}
    }
    if(std::abs(stick.forward)+std::abs(stick.right)>.01f)++s->moveAppliedTicks;
}
static void installInputHook(GameState* s){
    s->input=s->viewport->Input;if(!s->input)throw std::runtime_error("Input subsystem unavailable");
    auto address=renderExport(GetModuleHandleW(L"Engine.dll"),"?ReadInput@UInput@@");
    if(!address)throw std::runtime_error("Input export unavailable");
    s->inputOriginalTable=*(void***)s->input;memcpy(s->inputTable,s->inputOriginalTable,sizeof(s->inputTable));
    int slot=-1;for(int i=0;i<64;++i)if(canonicalAddress(s->inputTable[i])==canonicalAddress(address)){slot=i;break;}
    if(slot<0){GLog->Logf(TEXT("[DeusExVR] Input class=%s table=%p export=%p"),s->input->GetClass()->GetName(),s->inputOriginalTable,address);throw std::runtime_error("Input virtual table does not match exported function");}
    s->readInput=(ReadInputFn)s->inputTable[slot];s->inputTable[slot]=(void*)&readInputHook;*(void***)s->input=s->inputTable;
    GLog->Logf(TEXT("[DeusExVR] Verified ReadInput hook slot=%d; head-relative movement=%d"),slot,s->headRelativeMovement?1:0);
}
static void __fastcall hudDrawHook(UObject* object,void*,void* gc){auto s=active;if(!s)return;const bool previous=s->targetHudPass;s->targetHudPass=true;s->hudDraw(object,gc);s->targetHudPass=previous;}
static void __fastcall hudPostHook(UObject* object,void*,void* gc){auto s=active;if(!s)return;const bool previous=s->targetHudPass;s->targetHudPass=true;s->hudPost(object,gc);s->targetHudPass=previous;}
static void installFrameHudHook(GameState* s){
    if(!s->hudClass)return;
    auto module=GetModuleHandleW(L"Extension.dll");if(!module)return;
    auto draw=renderExport(module,"?Draw@XWindow@@"),post=renderExport(module,"?PostDraw@XWindow@@");
    if(!draw||!post)return;
    for(FObjectIterator object(s->hudClass);object;++object){
        if(object->GetFlags()&RF_Destroyed)continue;
        auto table=*(void***)*object;MEMORY_BASIC_INFORMATION memory{};
        if(!VirtualQuery(table,&memory,sizeof(memory))||(BYTE*)table+sizeof(s->hudTable)>(BYTE*)memory.BaseAddress+memory.RegionSize)continue;
        memcpy(s->hudTable,table,sizeof(s->hudTable));int drawSlot=-1,postSlot=-1;
        for(int i=0;i<256;++i){if(drawSlot<0&&table[i]==draw)drawSlot=i;if(postSlot<0&&table[i]==post)postSlot=i;}
        if(drawSlot<0||postSlot<0)continue;
        s->hudObject=*object;s->hudOriginalTable=table;s->hudDraw=(HudFn)draw;s->hudPost=(HudFn)post;
        s->hudTable[drawSlot]=(void*)&hudDrawHook;s->hudTable[postSlot]=(void*)&hudPostHook;
        *(void***)s->hudObject=s->hudTable;++s->targetHudHookFrames;return;
    }
}
static void restoreFrameHudHook(GameState* s){
    if(s->hudObject && *(void***)s->hudObject==s->hudTable)*(void***)s->hudObject=s->hudOriginalTable;
    s->hudObject=nullptr;s->targetHudPass=false;
}
static void __fastcall targetEventHook(UObject* object,void*,UFunction* function,void* parms,void* result){
    auto s=active;if(!s||!s->targetProcess)return;
    const bool drawing=_wcsicmp(function->GetName(),TEXT("DrawWindow"))==0;
    const bool previous=s->frobDrawPass;
    if(drawing){s->frobDrawPass=true;s->frobSolidTiles=0;s->labelAnchorReady=false;++s->targetDrawEvents;}
    s->targetProcess(object,function,parms,result);s->frobDrawPass=previous;
}
static void __fastcall augEventHook(UObject* object,void*,UFunction* function,void* parms,void* result){
    auto s=active;if(!s||!s->augProcess)return;
    const bool previous=s->augDrawPass;
    if(_wcsicmp(function->GetName(),TEXT("PostDrawWindow"))==0)s->augDrawPass=true;
    s->augProcess(object,function,parms,result);s->augDrawPass=previous;
}
// The accuracy brackets are drawn by the augmentation display, with or without augmentations.
static void installFrameAugHook(GameState* s){
    auto root=propertyObject(s->viewport->Actor,TEXT("rootWindow"));
    auto hud=root?propertyObject(root,TEXT("hud")):nullptr;
    auto window=hud?propertyObject(hud,TEXT("augDisplay")):nullptr;
    if(!window||(window->GetFlags()&RF_Destroyed))return;
    auto address=renderExport(GetModuleHandleW(L"Core.dll"),"?ProcessEvent@UObject@@");if(!address)return;
    auto table=*(void***)window;MEMORY_BASIC_INFORMATION memory{};
    if(!VirtualQuery(table,&memory,sizeof(memory))||(BYTE*)table+sizeof(s->augTable)>(BYTE*)memory.BaseAddress+memory.RegionSize)return;
    int slot=-1;for(int i=0;i<256;++i)if(canonicalAddress(table[i])==canonicalAddress(address)){slot=i;break;}
    if(slot<0)return;
    memcpy(s->augTable,table,sizeof(s->augTable));s->augWindow=window;s->augOriginalTable=table;s->augProcess=(ProcessEventFn)table[slot];
    s->augTable[slot]=(void*)&augEventHook;*(void***)window=s->augTable;
}
static void restoreFrameAugHook(GameState* s){
    if(s->augWindow&&*(void***)s->augWindow==s->augTable)*(void***)s->augWindow=s->augOriginalTable;
    s->augWindow=nullptr;s->augDrawPass=false;
}
static void installFrameTargetHook(GameState* s){
    installFrameAugHook(s);
    auto root=propertyObject(s->viewport->Actor,TEXT("rootWindow"));
    auto hud=root?propertyObject(root,TEXT("hud")):nullptr;
    auto window=hud?propertyObject(hud,TEXT("frobDisplay")):nullptr;
    if(!window||(window->GetFlags()&RF_Destroyed))return;
    auto address=renderExport(GetModuleHandleW(L"Core.dll"),"?ProcessEvent@UObject@@");if(!address)return;
    auto table=*(void***)window;MEMORY_BASIC_INFORMATION memory{};
    if(!VirtualQuery(table,&memory,sizeof(memory))||(BYTE*)table+sizeof(s->targetTable)>(BYTE*)memory.BaseAddress+memory.RegionSize)return;
    int slot=-1;for(int i=0;i<256;++i)if(canonicalAddress(table[i])==canonicalAddress(address)){slot=i;break;}
    if(slot<0)return;
    memcpy(s->targetTable,table,sizeof(s->targetTable));s->targetWindow=window;s->targetOriginalTable=table;s->targetProcess=(ProcessEventFn)table[slot];
    s->targetTable[slot]=(void*)&targetEventHook;*(void***)window=s->targetTable;++s->targetHudHookFrames;
}
static void restoreFrameTargetHook(GameState* s){
    restoreFrameAugHook(s);
    if(s->targetWindow&&*(void***)s->targetWindow==s->targetTable)*(void***)s->targetWindow=s->targetOriginalTable;
    s->targetWindow=nullptr;s->frobDrawPass=false;
}
static ULevel* __fastcall loadMapHook(UGameEngine* engine,void*,const FURL& url,UPendingLevel* pending,const TMap<FString,FString>* travel,FString& error){
    auto s=active;if(!s)return nullptr;
    s->loading=true;s->inputWaitingForWorld=true;
    restoreFrameHudHook(s);restoreFrameTargetHook(s);
    s->currentLevel=nullptr;s->haveCamera=s->haveEyeViews=false;
    s->controllerAim=s->independentAim=false;s->pointerPawn=s->viewPawn=s->controlsPawn=nullptr;
    s->menu.open=false;s->crouchToggle=s->walkToggle=false;s->headLeanActive=s->leanCompensate=false;
    GLog->Log(TEXT("[DeusExVR] Level load started; controller input suspended"));
    auto result=s->loadMap(engine,url,pending,travel,error);
    s->loading=false;GLog->Log(TEXT("[DeusExVR] Level load returned; awaiting first world frame"));return result;
}
static void installLoadHook(GameState* s){
    s->engine=Cast<UGameEngine>(s->viewport->GetOuterUClient()->Engine);
    if(!s->engine)throw std::runtime_error("Game engine does not match supported class");
    s->engineOriginalTable=*(void***)s->engine;
    memcpy(s->engineTable,s->engineOriginalTable,sizeof(s->engineTable));int slot=-1;
    for(const auto candidate:{renderExport(GetModuleHandleW(L"Extension.dll"),"?LoadMap@XGameEngineExt@@"),renderExport(GetModuleHandleW(L"Engine.dll"),"?LoadMap@UGameEngine@@")}){
        if(!candidate)continue;
        for(int i=0;i<128;++i)if(canonicalAddress(s->engineTable[i])==canonicalAddress(candidate)){slot=i;break;}
        if(slot>=0)break;
    }
    if(slot<0)throw std::runtime_error("Cannot verify game LoadMap function");
    s->loadMap=(LoadMapFn)s->engineTable[slot];s->engineTable[slot]=(void*)&loadMapHook;*(void***)s->engine=s->engineTable;
    GLog->Logf(TEXT("[DeusExVR] Verified level-load guard slot=%d"),slot);
}
static void installHooks(GameState* s){
    s->render=s->viewport->GetOuterUClient()->Engine->Render;
    if(!s->render)throw std::runtime_error("Game renderer is unavailable");
    auto module=GetModuleHandleW(L"Render.dll");if(!module)throw std::runtime_error("Render.dll is not loaded");
    void* master=renderExport(module,"?CreateMasterFrame@URender@@");
    void* world=renderExport(module,"?DrawWorld@URender@@");
    void* actor=renderExport(module,"?DrawActor@URender@@");
    if(!master||!world||!actor)throw std::runtime_error("Camera/actor exports do not match the supported engine");
    s->originalTable=*(void***)s->render;
    memcpy(s->hookTable,s->originalTable,sizeof(s->hookTable));
    int masterSlot=-1,worldSlot=-1,actorSlot=-1;
    for(int i=0;i<64;++i){if(s->hookTable[i]==master)masterSlot=i;if(s->hookTable[i]==world)worldSlot=i;if(s->hookTable[i]==actor)actorSlot=i;}
    if(masterSlot<0||worldSlot<0||actorSlot<0)throw std::runtime_error("Camera/actor vtable does not match exported engine functions");
    s->master=(MasterFn)master;s->world=(WorldFn)world;s->actor=(ActorFn)actor;
    s->hookTable[masterSlot]=(void*)&masterHook;s->hookTable[worldSlot]=(void*)&worldHook;
    s->hookTable[actorSlot]=(void*)&actorHook;
    *(void***)s->render=s->hookTable;
    GLog->Logf(TEXT("[DeusExVR] Verified instance hooks master=%d world=%d actor=%d"),masterSlot,worldSlot,actorSlot);
}
static seated::Vec3 col(const vr::HmdMatrix34_t& m,int i){return {m.m[0][i],m.m[1][i],m.m[2][i]};}
static void __fastcall actorHook(URenderBase* render,void*,FSceneNode* frame,AActor* actor){
    auto s=active;if(!s)return;auto previous=s->renderingActor;const bool previousWeapon=s->renderingWeapon;s->renderingActor=actor;
    s->renderingWeapon=actor&&actor->IsA(AWeapon::StaticClass())&&actor->Owner==s->viewport->Actor&&actor==objectProperty(s->viewport->Actor,TEXT("inHand"));
    if(s->renderingWeapon){
        ++s->weaponActorCalls;
        if(s->weaponActorCalls==1)GLog->Logf(TEXT("[DeusExVR] Equipped weapon draw: source=(%.2f,%.2f,%.2f) forward=(%.3f,%.3f,%.3f) actor=(%.2f,%.2f,%.2f) eye=%d"),frame->Coords.Origin.X,frame->Coords.Origin.Y,frame->Coords.Origin.Z,frame->Coords.ZAxis.X,frame->Coords.ZAxis.Y,frame->Coords.ZAxis.Z,actor->Location.X,actor->Location.Y,actor->Location.Z,s->eye);
    }
    if(!(s->eye==2&&s->renderingWeapon))s->actor(render,frame,actor);
    s->renderingActor=previous;s->renderingWeapon=previousWeapon;
}
static FSceneNode* __fastcall masterHook(URenderBase* render,void*,UViewport* viewport,FVector location,FRotator rotation,FScreenBounds* bounds){
    auto s=active;if(!s)return nullptr;
    if(s->loading)return s->master(render,viewport,location,rotation,bounds);
    auto player=viewport->Actor;
    if(s->headLeanActive){
        const float lean=floatProperty(player,TEXT("curLeanDist"));rotation.Roll-=appRound(lean*20.f);
        if(s->leanCompensate)location-=(GMath.UnitCoords/FRotator(0,player->Rotation.Yaw,0)).YAxis*lean;
    }
    if(s->independentAim&&s->viewPawn!=player){s->independentAim=false;s->viewPawn=nullptr;stopControllerAim(s);}
    if(s->independentAim){
        // Native mouse/body turns move view and aim by the same delta. The
        // controller's retained aim offset itself must never rotate the view.
        if(!s->controllerAim){const FRotator change=player->ViewRotation-s->lastAimRotation;
            s->controllerViewBase.Pitch+=change.Pitch;s->controllerViewBase.Yaw+=change.Yaw;}
        s->lastAimRotation=player->ViewRotation;
    }
    ++s->masterCalls;s->gameLocation=location;s->gameRotation=rotation;s->haveCamera=true;
    return s->master(render,viewport,location,rotation,bounds);
}
static void __fastcall worldHook(URenderBase* render,void*,FSceneNode* frame){
    auto s=active;if(!s)return;
    if(s->loading)return;
    if(s->inputWaitingForWorld){
        if(!frame->Viewport->Actor||frame->Viewport->Actor->GetLevel()!=frame->Level)return;
        s->inputWaitingForWorld=false;s->levelName[0]=0;s->currentLevel=frame->Level;
        GLog->Log(TEXT("[DeusExVR] New world frame ready; controller input resumed"));
    }
    s->currentLevel=frame->Level;
    ++s->worldCalls;
    if(s->eye>=0){s->world(render,frame);return;}
    if(!s->tracking || !s->haveCamera)return;
    const TCHAR* levelName=frame->Level->GetOuter()->GetName();
    if(_wcsicmp(levelName,s->levelName)!=0){
        wcsncpy_s(s->levelName,levelName,_TRUNCATE);s->currentLevel=frame->Level;
        s->simMapFrames=0;s->simSetup=false;s->diagnosticTarget=nullptr;
    }
    if(s->desktopSimulation && s->simScenario && _wcsicmp(levelName,s->startMap)==0){
        ++s->simMapFrames;
        const int phase=Min(7,Max(0,(s->simMapFrames-90)/60));
        const auto& test=simulationCases[phase];
        s->simYaw=test.yaw;s->simPitch=test.pitch;s->simRoll=test.roll;s->simPosition=test.position;
        s->simPhase=phase;simulationPose(s);
        if(s->simMapFrames==90+phase*60+45)s->pendingAudit=true;
    }
    if(s->worldCalls==1)GLog->Logf(TEXT("[DeusExVR] Viewport=%dx%d rootFrame=%dx%d GPU=%dx%d"),frame->Viewport->SizeX,frame->Viewport->SizeY,frame->X,frame->Y,s->width,s->height);
    auto& pose=s->pose.mDeviceToAbsoluteTracking;
    auto player=frame->Viewport->Actor;
    // Conversations and other third-person cameras choose their own direction.
    // The retained body direction only belongs to the first-person view.
    auto talk=propertyObject(player,TEXT("conPlay"));
    const bool directedCamera=player->bBehindView||(talk&&propertyObject(talk,TEXT("conWinThird")));
    const FCoords body=GMath.UnitCoords/(s->independentAim&&!directedCamera?s->controllerViewBase:s->gameRotation);
    const FRotator viewBefore=player->ViewRotation,actorBefore=player->Rotation;
    // Gameplay aim and interaction selection belong to the pawn, not PlayerCalcView.
    s->aimRotation=player->ViewRotation;
    auto held=objectProperty(player,TEXT("inHand"));
    const bool weaponAim=held&&held->IsA(AWeapon::StaticClass());
    // HighlightCenterObject uses BaseEyeHeight, while weapon aiming uses the
    // current eye height. Preserve weapon behavior and match unarmed pickup aim.
    s->aimOrigin=player->Location+FVector(0,0,weaponAim?player->EyeHeight:player->BaseEyeHeight);
    s->aimDirection=(GMath.UnitCoords/s->aimRotation).XAxis;
    s->aimPoint=s->aimOrigin+s->aimDirection*8192.f;
    FCheckResult aimHit(1.f);
    frame->Level->SingleLineCheck(aimHit,player,s->aimPoint,s->aimOrigin,TRACE_ProjTargets);
    if(aimHit.Time<1.f)s->aimPoint=aimHit.Location;
    seated::Camera bodyCamera{plain(s->gameLocation),plain(body.XAxis),plain(body.YAxis),plain(body.ZAxis)};
    seated::Orientation head{ s->anchor.direction(col(pose,0)),s->anchor.direction(col(pose,1)),s->anchor.direction(col(pose,2)) };
    auto headDelta=s->anchor.direction(col(pose,3)-s->anchor.position);
    s->headCamera=seated::composeEye(bodyCamera,head,headDelta,seated::Orientation{}, {},48.f);
    for(int e=0;e<2;++e){
        const auto& eye=s->eyeToHead[e];
        const auto camera=seated::composeEye(bodyCamera,head,headDelta,orientation(eye),col(eye,3),48.f);
        FCoords axes(FVector(0,0,0),engine(camera.forward),engine(camera.right),engine(camera.up));
        FRotator rotation=axes.OrthoRotation();
        FVector location=engine(camera.origin);
        const FLOAT oldFov=frame->Viewport->Actor->FovAngle;
        const auto& t=s->tangents[e];
        const float maxH=Max(fabsf(t[0]),fabsf(t[1]));
        const float maxV=Max(fabsf(t[2]),fabsf(t[3]));
        const float symmetric=Max(maxH,maxV*static_cast<float>(frame->X)/frame->Y);
        frame->Viewport->Actor->FovAngle=2.f*atanf(symmetric)*180.f/3.14159265359f;
        // Creating another master frame overwrites URender's memory-stack marks.
        // Clone the existing root instead; its normal FinishMasterFrame owns all allocations.
        FSceneNode eyeFrame=*frame;
        eyeFrame.Child=nullptr;eyeFrame.Sibling=nullptr;eyeFrame.Sprite=nullptr;
        eyeFrame.Draw[0]=eyeFrame.Draw[1]=eyeFrame.Draw[2]=nullptr;
        eyeFrame.ComputeRenderSize();
        eyeFrame.ComputeRenderCoords(location,rotation);
        s->eyeCoords[e]=eyeFrame.Coords;
        s->eyeCameras[e]={plain(eyeFrame.Coords.Origin),plain(eyeFrame.Coords.ZAxis),plain(eyeFrame.Coords.XAxis),plain(eyeFrame.Coords.YAxis)*-1.f};
        const auto probe=camera.origin+camera.forward*256.f+camera.right*32.f+camera.up*16.f;
        const auto expected=camera.viewPoint(probe),actual=plain(engine(probe).TransformPointBy(eyeFrame.Coords));
        s->cameraMathError=Max(s->cameraMathError,seated::length(actual-expected));
        FSpanBuffer span;
        span.AllocIndexForScreen(eyeFrame.X,eyeFrame.Y,&GSceneMem);
        eyeFrame.Span=&span;
        s->eye=e;s->world(render,&eyeFrame);
        frame->Viewport->Actor->FovAngle=oldFov;
    }
    if(s->scopeZoom>1.f&&scopeVisible(player)){
        // Shots leave from BaseEyeHeight along ViewRotation, so the picture's centre is the point of aim.
        const float half=scopeTangent/s->scopeZoom;const float edges[]={-half,half,-half,half};memcpy(s->tangents[2],edges,sizeof(edges));
        const FLOAT oldFov=player->FovAngle;player->FovAngle=2.f*atanf(half*Max(1.f,static_cast<float>(frame->X)/frame->Y))*180.f/3.14159265359f;
        FSceneNode scope=*frame;scope.Child=nullptr;scope.Sibling=nullptr;scope.Sprite=nullptr;scope.Draw[0]=scope.Draw[1]=scope.Draw[2]=nullptr;
        scope.ComputeRenderSize();scope.ComputeRenderCoords(player->Location+FVector(0,0,player->BaseEyeHeight),player->ViewRotation);
        s->eyeCoords[2]=scope.Coords;s->eyeCameras[2]={plain(scope.Coords.Origin),plain(scope.Coords.ZAxis),plain(scope.Coords.XAxis),plain(scope.Coords.YAxis)*-1.f};
        FSpanBuffer span;span.AllocIndexForScreen(scope.X,scope.Y,&GSceneMem);scope.Span=&span;
        s->eye=2;s->world(render,&scope);player->FovAngle=oldFov;s->scopeReady=true;
    }
    if(player->ViewRotation!=viewBefore || player->Rotation!=actorBefore)++s->aimMutationViolations;
    s->eye=-1;s->haveEyeViews=true;++s->stereoFrames;
}
static void scopeVertex(GameState* s,int eye,GameVertex& out,float x,float y,float shade){
    const float size=2.f*scopeTangent*s->hudDistance;
    const auto point=seated::hudEyePoint(orientation(s->eyeToHead[eye]),col(s->eyeToHead[eye],3),x,y,s->hudDistance,size,size,s->hudDownDegrees);
    const auto clip=seated::projectUnrealView(point,s->tangents[eye]);
    out.x=clip.x;out.y=clip.y;out.z=clip.w*.5f;out.w=clip.w;out.u=x;out.v=y;out.r=out.g=out.b=shade;out.a=1;
}
static void drawScopePicture(GameState* s){
    auto picture=gameGPUScope(s->gpu);constexpr int segments=64;
    for(int pass=0;pass<2;++pass)for(int eye=0;eye<2;++eye){
        // A dark rim first, then the magnified view.
        const float radius=pass?.5f:.53f;GameVertex vertices[segments*3]{};
        for(int i=0;i<segments;++i){auto v=vertices+i*3;scopeVertex(s,eye,v[0],.5f,.5f,pass?1.f:0.f);
            for(int k=0;k<2;++k){const float a=(i+k)*6.28318530718f/segments;scopeVertex(s,eye,v[1+k],.5f+radius*cosf(a),.5f+radius*sinf(a),pass?1.f:0.f);}}
        gameGPUDraw(s->gpu,eye,vertices,segments*3,pass?picture:nullptr,nullptr,0,true);
    }
}
// Replace the stock full-screen scope with a round picture on the HUD plane.
static bool drawScopeTile(GameState* s,FSceneNode* frame,FTextureInfo& info,const TCHAR* name,float x,float y,float xl,float yl,float u,float v,float ul,float vl,const FPlane& color,DWORD flags){
    if(!s->scopeReady||s->eye>=0)return false;
    if(_wcsicmp(name,TEXT("Solid"))==0){
        const bool black=color.X+color.Y+color.Z<.01f,left=x<1.f,right=x+xl>frame->FX-1.f;
        return black&&((left&&right&&yl>8.f)||((left||right)&&yl>250.f&&yl<260.f));
    }
    const bool scope=_wcsnicmp(name,TEXT("HUDScope"),8)==0,binoculars=_wcsnicmp(name,TEXT("HUDBinocular"),12)==0;if(!scope&&!binoculars)return false;
    if(wcsstr(name,TEXT("View"))){if(_wcsicmp(name,TEXT("HUDBinocularView_2"))!=0)drawScopePicture(s);return true;}
    const float area=scope?256.f:512.f;auto material=texture(s,&info,(flags&PF_Masked)!=0);
    const float xx[]={x,x+xl,x+xl,x},yy[]={y,y,y+yl,y+yl},uu[]={u,u+ul,u+ul,u},vv[]={v,v,v+vl,v+vl};const int idx[]={0,1,2,0,2,3};
    for(int e=0;e<2;++e){GameVertex vertices[6]{};for(int i=0;i<6;++i){const int n=idx[i];auto& out=vertices[i];
        scopeVertex(s,e,out,(xx[n]-frame->FX*.5f)/area+.5f,(yy[n]-frame->FY*.5f)/area+.5f,1);
        out.u=uu[n]/info.USize;out.v=vv[n]/info.VSize;out.r=color.X;out.g=color.Y;out.b=color.Z;
    }gameGPUDraw(s->gpu,e,vertices,6,material,nullptr,flags,true);}
    return true;
}
static void drawAimReticle(GameState* s){
    if(s->scopeReady||!s->crosshairWanted||!s->reticleRequested||!s->haveEyeViews||s->viewport->Actor->bBehindView)return;
    for(int eye=0;eye<2;++eye){
        auto target=seated::projectTarget(s->eyeCameras[eye],plain(s->aimPoint),s->tangents[eye]);if(!target.visible)continue;
        // Four arms around the traced gameplay target, with a fixed readable pixel size.
        const float sx=2.f/s->width,sy=2.f/s->height;
        const float boxes[4][4]={{-7,-0.75f,-3,0.75f},{3,-0.75f,7,0.75f},{-0.75f,-7,0.75f,-3},{-0.75f,3,0.75f,7}};
        GameVertex vertices[24]{};const int idx[]={0,1,2,0,2,3};
        for(int arm=0;arm<4;++arm){auto b=boxes[arm];float x[]={b[0],b[2],b[2],b[0]},y[]={b[1],b[1],b[3],b[3]};for(int i=0;i<6;++i){auto& v=vertices[arm*6+i];v.x=target.x+x[idx[i]]*sx;v.y=target.y+y[idx[i]]*sy;v.w=1;v.r=v.g=v.b=v.a=1;}}
        gameGPUDraw(s->gpu,eye,vertices,24,nullptr,nullptr,0,true);++s->reticleDraws;
    }
}
static bool diagnosticObjectCall(UObject* object,const TCHAR* name,UObject* value){
    auto fn=object->FindFunction(FName(name,FNAME_Find));if(!fn)return false;
    std::vector<BYTE> parms(fn->ParmsSize,0);UProperty* input=nullptr;
    for(UField* field=fn->Children;field;field=field->Next){
        if(!field->IsA(UProperty::StaticClass()))continue;
        auto property=(UProperty*)field;
        if((property->PropertyFlags&CPF_Parm)&&!(property->PropertyFlags&CPF_ReturnParm)){
            if(property->IsA(UObjectProperty::StaticClass())){if(input)return false;input=property;}
            else if(!(property->PropertyFlags&CPF_OptionalParm))return false;
        }
    }
    if(!input||input->ArrayDim!=1||input->ElementSize!=sizeof(UObject*)||input->Offset<0||input->Offset+input->ElementSize>fn->ParmsSize)return false;
    auto expected=((UObjectProperty*)input)->PropertyClass;
    if(value && !value->IsA(expected))return false;
    *(UObject**)(parms.data()+input->Offset)=value;object->ProcessEvent(fn,parms.data());return true;
}
static void setupDiagnosticScene(GameState* s){
    if(s->simButtons&&!s->simSetup&&s->currentLevel&&_wcsicmp(s->levelName,s->startMap)==0){
        s->simSetup=true;AActor* pistol=nullptr;
        for(const auto name:{TEXT("DeusEx.WeaponPistol"),TEXT("DeusEx.WeaponCrowbar")}){
            auto cls=UObject::StaticLoadClass(AActor::StaticClass(),nullptr,name,nullptr,LOAD_NoWarn,nullptr);
            if(cls){auto weapon=s->currentLevel->SpawnActor(cls,NAME_None,s->viewport->Actor,s->viewport->Actor,s->viewport->Actor->Location,FRotator(0,0,0),nullptr,1);
                if(weapon){diagnosticObjectCall(weapon,TEXT("GiveTo"),s->viewport->Actor);if(!pistol)pistol=weapon;}}
        }
        if(pistol)diagnosticObjectCall(s->viewport->Actor,TEXT("PutInHand"),pistol);
    }
    if(!s->simScenario||s->simSetup||s->simMapFrames<30||!s->currentLevel)return;
    s->simSetup=true;
    auto player=s->viewport->Actor;
    auto cls=UObject::StaticLoadClass(AActor::StaticClass(),nullptr,TEXT("DeusEx.CrateUnbreakableSmall"),nullptr,LOAD_NoWarn,nullptr);
    if(cls){
        auto location=s->aimOrigin+s->aimDirection*64.f;
        s->diagnosticTarget=s->currentLevel->SpawnActor(cls,NAME_None,nullptr,player,location,FRotator(0,0,0),nullptr,1);
        if(s->diagnosticTarget)s->diagnosticTarget->setPhysics(PHYS_None);
    }
    bool grant=false,select=false;AActor* weapon=nullptr;
    if(s->simEquip){
        auto weaponClass=UObject::StaticLoadClass(AActor::StaticClass(),nullptr,TEXT("DeusEx.WeaponPistol"),nullptr,LOAD_NoWarn,nullptr);
        if(weaponClass){weapon=s->currentLevel->SpawnActor(weaponClass,NAME_None,player,player,player->Location,FRotator(0,0,0),nullptr,1);if(weapon){grant=diagnosticObjectCall(weapon,TEXT("GiveTo"),player);select=diagnosticObjectCall(player,TEXT("PutInHand"),weapon);}}
    }
    GLog->Logf(TEXT("[DeusExVR] Desktop diagnostic setup: target=%hs pistol=%hs giveTo=%d putInHand=%d"),objectName(s->diagnosticTarget).c_str(),objectName(weapon).c_str(),grant,select);
}
static void auditAim(GameState* s){
    if(!s->pendingAudit||!s->audit||!s->haveEyeViews)return;
    s->pendingAudit=false;const auto& test=simulationCases[s->simPhase];
    auto player=s->viewport->Actor;
    const auto reticle=seated::projectTarget(s->eyeCameras[0],plain(s->aimPoint),s->tangents[0]);
    const auto frob=objectProperty(player,TEXT("FrobTarget"));
    if(s->auditRows==0)fprintf(s->audit,"phase,name,headYaw,headPitch,headRoll,headX,headY,headZ,aimPitch,aimYaw,aimRoll,aimX,aimY,aimZ,originX,originY,originZ,hitX,hitY,hitZ,viewX,viewY,viewZ,reticleVisible,reticleX,reticleY,frobTarget,diagnosticTarget,weapon,aimMutations,cameraMathError,reticleDraws,postWorldMeshes,weaponDraws\n");
    fprintf(s->audit,"%d,%s,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%.6f,%.6f,%s,%s,%s,%llu,%.6f,%llu,%llu,%llu\n",
        s->simPhase,test.name,s->simYaw,s->simPitch,s->simRoll,s->simPosition.x,s->simPosition.y,s->simPosition.z,
        s->aimRotation.Pitch,s->aimRotation.Yaw,s->aimRotation.Roll,s->aimDirection.X,s->aimDirection.Y,s->aimDirection.Z,
        s->aimOrigin.X,s->aimOrigin.Y,s->aimOrigin.Z,s->aimPoint.X,s->aimPoint.Y,s->aimPoint.Z,
        s->eyeCameras[0].forward.x,s->eyeCameras[0].forward.y,s->eyeCameras[0].forward.z,
        reticle.visible?1:0,reticle.x,reticle.y,objectName(frob).c_str(),objectName(s->diagnosticTarget).c_str(),objectName(objectProperty(player,TEXT("inHand"))).c_str(),
        static_cast<unsigned long long>(s->aimMutationViolations),s->cameraMathError,static_cast<unsigned long long>(s->reticleDraws),static_cast<unsigned long long>(s->postWorldMeshes),static_cast<unsigned long long>(s->weaponMeshDraws));
    fflush(s->audit);++s->auditRows;
    char prefix[96];sprintf_s(prefix,"VRAim-%d-%s",s->simPhase,test.name);gameGPUCapture(s->gpu,prefix);
    GLog->Logf(TEXT("[DeusExVR] Desktop audit %d %hs: frob=%hs inHand=%hs aimMutations=%I64u cameraMathError=%.6f"),s->simPhase,test.name,objectName(frob).c_str(),objectName(objectProperty(player,TEXT("inHand"))).c_str(),s->aimMutationViolations,s->cameraMathError);
}
static GameTexture* texture(GameState* s,FTextureInfo* info){return texture(s,info,false);}
static GameTexture* texture(GameState* s,FTextureInfo* info,bool masked){
    if(!info)return nullptr;
    const uint64_t key=static_cast<uint64_t>(info->CacheID)^(masked?0x8000000000000000ull:0);
    auto found=s->textures.find(key);
    if(found!=s->textures.end() && !info->bRealtimeChanged)return found->second;
    if(!info->Mips[0] || !info->Mips[0]->DataPtr)info->Load();
    if(!info->Mips[0]||!info->Mips[0]->DataPtr)return nullptr;
    auto mip=info->Mips[0];const int w=mip->USize,h=mip->VSize;
    if(w<=0||h<=0||w>4096||h>4096)return nullptr;
    const auto* src=(const unsigned char*)mip->DataPtr;
    std::vector<unsigned char> pixels(static_cast<size_t>(w)*h*4);
    if(info->Format==TEXF_P8 && info->Palette){
        paletteToRgba(info->Palette,src,pixels.data(),static_cast<size_t>(w)*h,masked);
    }else if(info->Format==TEXF_RGBA7||info->Format==TEXF_RGBA8){
        const int scale=info->Format==TEXF_RGBA7?2:1;
        for(int i=0;i<w*h;++i){pixels[i*4]=Min(255,src[i*4+2]*scale);pixels[i*4+1]=Min(255,src[i*4+1]*scale);pixels[i*4+2]=Min(255,src[i*4]*scale);pixels[i*4+3]=255;}
    }else{return nullptr;}
    GameTexture* t=gameGPUTexture(s->gpu,w,h,pixels.data());
    if(found!=s->textures.end()){gameGPUFreeTexture(found->second);found->second=t;}else s->textures.emplace(key,t);
    return t;
}
static GameVertex vertex(GameState* s,FSceneNode* frame,FVector point,float u,float v,FPlane color){
    GameVertex out{};out.u=u;out.v=v;out.r=color.X;out.g=color.Y;out.b=color.Z;out.a=color.W;
    if(s->eye>=0){auto clip=seated::projectUnrealView({point.X,point.Y,point.Z},s->tangents[s->eye]);out.x=clip.x;out.y=clip.y;out.z=clip.z;out.w=clip.w;}
    else {out.x=(point.X/frame->FX*2-1)*0.8f;out.y=(1-point.Y/frame->FY*2)*0.6f;out.z=0;out.w=1;}
    return out;
}
static void drawControlMenu(GameState* s){
    s->menu.update(s->gpu);const float xs[]={.16f,.84f,.84f,.16f},ys[]={.18f,.18f,.82f,.82f};
    const float us[]={0,1,1,0},vs[]={0,0,1,1};const int idx[]={0,1,2,0,2,3};
    for(int e=0;e<2;++e){GameVertex vertices[6]{};for(int i=0;i<6;++i){const int n=idx[i];
        const auto point=seated::hudEyePoint(orientation(s->eyeToHead[e]),col(s->eyeToHead[e],3),xs[n],ys[n],s->hudDistance,s->hudWidth,s->hudWidth*s->height/s->width,s->menuDownDegrees);
        const auto clip=seated::projectUnrealView(point,s->tangents[e]);auto& v=vertices[i];
        v.x=clip.x;v.y=clip.y;v.z=clip.w*.5f;v.w=clip.w;v.u=us[n];v.v=vs[n];v.r=v.g=v.b=v.a=1;
    }gameGPUDraw(s->gpu,e,vertices,6,s->menu.texture,nullptr,0,true);}
    if(s->simButtons&&s->simButtonTick==735)gameGPUCapture(s->gpu,"VR-control-selector");
}

class UVRRenderDevice : public URenderDevice {
    DECLARE_CLASS(UVRRenderDevice,URenderDevice,CLASS_Config)
public:
    UVRRenderDevice(){}
    void StaticConstructor(){}
    GameState* state=nullptr;
    UBOOL Init(UViewport* v,INT x,INT y,INT bytes,UBOOL fullscreen) override;
    UBOOL SetRes(INT x,INT y,INT bytes,UBOOL fullscreen) override;
    void Exit() override;
    void Flush(UBOOL) override {if(state){for(auto& t:state->textures)gameGPUFreeTexture(t.second);state->textures.clear();}}
    UBOOL Exec(const TCHAR* cmd,FOutputDevice& out) override {
        if(ParseCommand(&cmd,TEXT("VRRECENTER"))){if(state)state->recenterRequested=true;GLog->Log(TEXT("[DeusExVR] Recenter command received"));return 1;}
        if(state){
            if(ParseCommand(&cmd,TEXT("VRPOINTEROFF"))){state->pointerHand=-1;stopControllerAim(state);return 1;}
            if(ParseCommand(&cmd,TEXT("VRUILOWER"))){state->hudDownDegrees=Min(20.f,state->hudDownDegrees+2);state->menuDownDegrees=Min(20.f,state->menuDownDegrees+2);state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRUIHIGHER"))){state->hudDownDegrees=Max(-10.f,state->hudDownDegrees-2);state->menuDownDegrees=Max(-10.f,state->menuDownDegrees-2);state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRUILEVEL"))){state->hudDownDegrees=state->menuDownDegrees=0;state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRHANDSMALLER"))){state->viewModelScale=Max(.5f,state->viewModelScale-.05f);state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRHANDLARGER"))){state->viewModelScale=Min(1.25f,state->viewModelScale+.05f);state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRQUALITYUP"))){auto p=seated::stepResolution(state->requestedResolution,true);state->requestedResolution=p.width;state->requestedResolutionHeight=p.height;state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRQUALITYDOWN"))){auto p=seated::stepResolution(state->requestedResolution,false);state->requestedResolution=p.width;state->requestedResolutionHeight=p.height;state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRTEXTLARGER"))){state->targetTextScale=Min(2.f,state->targetTextScale+.1f);state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRTEXTSMALLER"))){state->targetTextScale=Max(1.f,state->targetTextScale-.1f);state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRHUDLARGER"))){state->hudRatio=Min(2.2f,state->hudRatio*1.15f);state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRHUDSMALLER"))){state->hudRatio=Max(.6f,state->hudRatio/1.15f);state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRUIFILTER"))){state->uiPoint=!state->uiPoint;state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRUIDIM"))){state->uiBrightness=Max(.5f,state->uiBrightness-.1f);state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRUIBRIGHTER"))){state->uiBrightness=Min(1.f,state->uiBrightness+.1f);state->visualDirty=true;return 1;}
            if(ParseCommand(&cmd,TEXT("VRHUDDISTANCE"))){state->hudDistance=state->hudDistance>=143.f?72.f:state->hudDistance+24.f;state->visualDirty=true;return 1;}
        }
        if(state&&state->desktopSimulation&&!state->simScenario){
            if(ParseCommand(&cmd,TEXT("VRSIMLEFT"))){state->simYaw-=15;return 1;}
            if(ParseCommand(&cmd,TEXT("VRSIMRIGHT"))){state->simYaw+=15;return 1;}
            if(ParseCommand(&cmd,TEXT("VRSIMUP"))){state->simPitch=Min(75.f,state->simPitch+15);return 1;}
            if(ParseCommand(&cmd,TEXT("VRSIMDOWN"))){state->simPitch=Max(-75.f,state->simPitch-15);return 1;}
            if(ParseCommand(&cmd,TEXT("VRSIMNEUTRAL"))){state->simYaw=state->simPitch=state->simRoll=0;state->simPosition={};state->anchor.ready=false;return 1;}
        }
        return Super::Exec(cmd,out);
    }
    void Lock(FPlane,FPlane,FPlane,DWORD,BYTE*,INT*) override;
    void Unlock(UBOOL blit) override;
    void DrawComplexSurface(FSceneNode*,FSurfaceInfo&,FSurfaceFacet&) override;
    void DrawGouraudPolygon(FSceneNode*,FTextureInfo&,FTransTexture**,int,DWORD,FSpanBuffer*) override;
    void DrawTile(FSceneNode*,FTextureInfo&,FLOAT,FLOAT,FLOAT,FLOAT,FLOAT,FLOAT,FLOAT,FLOAT,FSpanBuffer*,FLOAT,FPlane,FPlane,DWORD) override;
    void Draw2DLine(FSceneNode*,FPlane,DWORD,FVector,FVector) override{}
    void Draw2DPoint(FSceneNode*,FPlane,DWORD,FLOAT,FLOAT,FLOAT,FLOAT,FLOAT) override{}
    void ClearZ(FSceneNode*) override {if(state)gameGPUClearDepth(state->gpu,state->eye);}
    void PushHit(const BYTE*,INT) override{}
    void PopHit(INT,UBOOL) override{}
    void GetStats(TCHAR* text) override {appSprintf(text,TEXT("DeusExVR experimental stereo"));}
    void ReadPixels(FColor*) override{}
};
IMPLEMENT_PACKAGE(DeusExVR);
IMPLEMENT_CLASS(UVRRenderDevice);

UBOOL UVRRenderDevice::Init(UViewport* v,INT x,INT y,INT,UBOOL){
    GLog->Log(TEXT("[DeusExVR] Native stereo renderer initializing"));Viewport=v;
    state=new GameState;state->owner=this;state->viewport=v;active=state;
    try{
        wchar_t iniName[MAX_PATH]=L"DeusExVR.ini";Parse(appCmdLine(),TEXT("INI="),iniName,MAX_PATH);
        GetFullPathNameW(iniName,MAX_PATH,state->iniPath,nullptr);
        state->desktopSimulation=GetPrivateProfileIntW(L"DeusExVR",L"DesktopSimulation",0,state->iniPath)!=0;
        state->simScenario=state->desktopSimulation&&GetPrivateProfileIntW(L"DeusExVR",L"SimScenario",0,state->iniPath)!=0;
        state->simButtons=state->desktopSimulation&&!state->simScenario&&GetPrivateProfileIntW(L"DeusExVR",L"SimButtonScenario",0,state->iniPath)!=0;
        if(state->simButtons){fopen_s(&state->buttonAudit,"VR-button-audit.csv","w");if(!state->buttonAudit)throw std::runtime_error("Cannot create button audit");fprintf(state->buttonAudit,"tick,fire,uiReady,weapon,presses,duck,velocityZ,aimYaw,cameraForwardX,cameraForwardY,controllerAim,menuOpen,menuSelected\n");}
        wchar_t controlPath[MAX_PATH];GetFullPathNameW(L"DeusExVR-controls.ini",MAX_PATH,controlPath,nullptr);
        state->menu.load(controlPath);
        state->questSetting=(int)GetPrivateProfileIntW(L"Input",L"QuestControls",-1,controlPath);
        const int beltPush=(int)GetPrivateProfileIntW(L"Input",L"BeltPushPercent",85,controlPath);
        state->beltPush=beltPush<=0?0.f:Max(50,Min(95,beltPush))/100.f;
        const int pointerPitch=(int)GetPrivateProfileIntW(L"Input",L"PointerPitchDegrees",-1,controlPath);
        state->pointerPitchAuto=pointerPitch<0;state->pointerPitch=(float)Min(90,pointerPitch);
        state->headLean=GetPrivateProfileIntW(L"Input",L"HeadLean",1,controlPath)!=0;
        state->simLean=state->desktopSimulation&&GetPrivateProfileIntW(L"DeusExVR",L"SimLeanScenario",0,state->iniPath)!=0;
        state->simLoadSlot=state->desktopSimulation?GetPrivateProfileIntW(L"DeusExVR",L"SimLoadSlot",-1,state->iniPath):-1;
        state->simLoadRemaining=state->simLoadSlot>=0?Max(1,Min(4,(int)GetPrivateProfileIntW(L"DeusExVR",L"SimLoadRepeat",1,state->iniPath))):0;
        if(state->simScenario||GetPrivateProfileIntW(L"DeusExVR",L"SimMovementScenario",0,state->iniPath))state->headLean=false;
        if(state->simLean){fopen_s(&state->leanAudit,"VR-lean-audit.csv","w");if(!state->leanAudit)throw std::runtime_error("Cannot open lean audit");fprintf(state->leanAudit,"phase,target,nativeLean,pawnY,cameraY,upY\n");}
        state->leanDeadzone=Max(1,Min(20,(int)GetPrivateProfileIntW(L"Input",L"LeanDeadzoneCm",4,controlPath)))*.01f;
        state->leanTiltDeadzone=(float)Max(2,Min(45,(int)GetPrivateProfileIntW(L"Input",L"LeanTiltDeadzoneDegrees",8,controlPath)));
        state->leanMax=Max(5,Min(60,(int)GetPrivateProfileIntW(L"Input",L"LeanMaxCm",25,controlPath)))*.48f;
        state->turnSpeed=(float)Max(0,Min(360,(int)GetPrivateProfileIntW(L"Input",L"TurnSpeed",0,controlPath)));
        state->simEquip=state->simScenario&&GetPrivateProfileIntW(L"DeusExVR",L"SimEquipWeapon",1,state->iniPath)!=0;
        state->simMovement=state->desktopSimulation&&!state->simScenario&&GetPrivateProfileIntW(L"DeusExVR",L"SimMovementScenario",0,state->iniPath)!=0;
        if(state->simMovement){fopen_s(&state->movementAudit,"VR-movement-audit.csv","w");if(!state->movementAudit)throw std::runtime_error("Cannot create movement audit");fprintf(state->movementAudit,"phase,deltaX,deltaY,deltaZ,aimMutation\n");}
        int32_t adapter=-1;
        if(state->desktopSimulation){
            GLog->Log(TEXT("[DeusExVR] DESKTOP SIMULATION: synthetic poses; no runtime or headset submission"));
            for(int e=0;e<2;++e){auto& eye=state->eyeToHead[e];eye.m[0][0]=eye.m[1][1]=eye.m[2][2]=1;eye.m[0][3]=e==0?-0.032f:0.032f;auto& t=state->tangents[e];t[0]=t[2]=-1;t[1]=t[3]=1;}
            if(state->simScenario){fopen_s(&state->audit,"VRAim-audit.csv","w");if(!state->audit)throw std::runtime_error("Cannot create desktop diagnostic audit");}
        }else{
            vr::EVRInitError error=vr::VRInitError_None;
            state->vr=vr::VR_Init(&error,vr::VRApplication_Scene);
            if(error)throw std::runtime_error(vr::VR_GetVRInitErrorAsEnglishDescription(error));
            state->initializedVR=true;
            if(!vr::VRCompositor())throw std::runtime_error("No VR compositor");
            vr::VRCompositor()->SetTrackingSpace(vr::TrackingUniverseStanding);
            for(int e=0;e<2;++e){state->vr->GetProjectionRaw(static_cast<vr::EVREye>(e),&state->tangents[e][0],&state->tangents[e][1],&state->tangents[e][2],&state->tangents[e][3]);state->eyeToHead[e]=state->vr->GetEyeToHeadTransform(static_cast<vr::EVREye>(e));}
            state->vr->GetDXGIOutputInfo(&adapter);if(adapter<0)throw std::runtime_error("No headset graphics adapter");
        }
        state->width=Max(320,Min(1600,static_cast<int>(GetPrivateProfileIntW(L"DeusExVR",L"RenderWidth",960,state->iniPath))));
        state->height=Max(320,Min(1600,static_cast<int>(GetPrivateProfileIntW(L"DeusExVR",L"RenderHeight",960,state->iniPath))));
        state->testSeconds=GetPrivateProfileIntW(L"DeusExVR",L"TestSeconds",0,state->iniPath);
        state->captureFrame=GetPrivateProfileIntW(L"DeusExVR",L"CaptureFrame",0,state->iniPath);
        GetPrivateProfileStringW(L"DeusExVR",L"StartMap",L"",state->startMap,128,state->iniPath);
        state->reprojectTargetHud=GetPrivateProfileIntW(L"DeusExVR",L"ReprojectTargetHUD",0,state->iniPath)!=0;
        state->headRelativeMovement=GetPrivateProfileIntW(L"DeusExVR",L"HeadRelativeMovement",1,state->iniPath)!=0;
        state->senseMovement=!state->desktopSimulation&&GetPrivateProfileIntW(L"DeusExVR",L"SenseMovement",1,state->iniPath)!=0;
        state->hudDistance=Max(48.f,Min(192.f,GetPrivateProfileIntW(L"DeusExVR",L"HudDistanceCm",200,state->iniPath)*.48f));
        state->hudWidth=state->hudDistance*1.2f;
        state->requestedResolution=Max(960,Min(3200,static_cast<int>(GetPrivateProfileIntW(L"DeusExVR",L"EyeResolution",state->desktopSimulation?960:1440,state->iniPath))));
        state->requestedResolutionHeight=Max(960,Min(3200,static_cast<int>(GetPrivateProfileIntW(L"DeusExVR",L"EyeResolutionHeight",state->requestedResolution==2844?2900:state->requestedResolution,state->iniPath))));
        state->targetTextScale=Max(1.f,Min(2.f,GetPrivateProfileIntW(L"DeusExVR",L"TargetTextPercent",135,state->iniPath)*.01f));
        state->hudRatio=Max(.6f,Min(2.2f,GetPrivateProfileIntW(L"DeusExVR",L"HudWidthPercent",120,state->iniPath)*.01f));
        state->hudDownDegrees=(float)Max(-10,Min(20,(int)GetPrivateProfileIntW(L"DeusExVR",L"HudDownDegrees",0,state->iniPath)));
        state->menuDownDegrees=(float)Max(-10,Min(20,(int)GetPrivateProfileIntW(L"DeusExVR",L"MenuDownDegrees",0,state->iniPath)));
        state->viewModelScale=Max(.5f,Min(1.25f,GetPrivateProfileIntW(L"DeusExVR",L"ViewModelScalePercent",100,state->iniPath)*.01f));
        state->uiPoint=GetPrivateProfileIntW(L"DeusExVR",L"UIPointFilter",1,state->iniPath)!=0;
        state->uiBrightness=Max(.5f,Min(1.f,GetPrivateProfileIntW(L"DeusExVR",L"UIBrightnessPercent",100,state->iniPath)*.01f));
        state->benchmark=GetPrivateProfileIntW(L"DeusExVR",L"FrameTiming",0,state->iniPath)!=0;
        QueryPerformanceFrequency(&state->cpuFrequency);
        if(state->benchmark){fopen_s(&state->timingAudit,"VR-frame-timing.csv","w");if(!state->timingAudit)throw std::runtime_error("Cannot open frame timing audit");fprintf(state->timingAudit,"frame,map,width,height,cpuRenderMs,gpuMs,gpuSample\n");}
        state->simVisual=state->desktopSimulation&&GetPrivateProfileIntW(L"DeusExVR",L"SimVisualScenario",0,state->iniPath)!=0;
        state->visualDirty=true;
        if(state->senseMovement){
            char manifest[MAX_PATH]{};GetFullPathNameA("DeusExVR-actions.json",MAX_PATH,manifest,nullptr);
            auto error=vr::VRInput()->SetActionManifestPath(manifest);
            state->inputActionsReady=error==vr::VRInputError_None&&
                vr::VRInput()->GetActionSetHandle("/actions/gameplay",&state->moveSet)==vr::VRInputError_None&&
                vr::VRInput()->GetActionHandle("/actions/gameplay/in/move",&state->moveAction)==vr::VRInputError_None;
            GLog->Logf(TEXT("[DeusExVR] Sense movement actions ready=%d manifestError=%d"),state->inputActionsReady?1:0,(int)error);
            const char* names[]={"use","fire","escape","inventory","next_weapon","toggle_crouch","jump","action_menu","recenter_left","recenter_right","scope_tap","walk_tap","menu_grip","goals","ammo_laser","augmentation"};
            for(int i=0;i<16;++i){char path[128];sprintf_s(path,"/actions/gameplay/in/%s",names[i]);
                const auto result=vr::VRInput()->GetActionHandle(path,&state->buttonActions[i]);
                GLog->Logf(TEXT("[DeusExVR] Controller action %hs handleError=%d"),names[i],(int)result);
            }
            GLog->Logf(TEXT("[DeusExVR] Menu selection axis handleError=%d"),(int)vr::VRInput()->GetActionHandle("/actions/gameplay/in/menu_select",&state->menuAxis));
            for(int h=0;h<2;++h)GLog->Logf(TEXT("[DeusExVR] Controller pointer hand=%d handleError=%d"),h,(int)vr::VRInput()->GetActionHandle(h==0?"/actions/gameplay/in/pointer_left":"/actions/gameplay/in/pointer_right",&state->pointerActions[h]));
        }
        if(state->reprojectTargetHud)state->hudClass=StaticLoadClass(UObject::StaticClass(),nullptr,TEXT("DeusEx.DeusExHUD"),nullptr,LOAD_NoWarn,nullptr);
        SpanBased=0;FullscreenOnly=0;SupportsFogMaps=0;SupportsDistanceFog=0;VolumetricLighting=0;
        ShinySurfaces=1;Coronas=1;HighDetailActors=1;SupportsTC=0;PrecacheOnFlip=0;SupportsLazyTextures=0;DetailTextures=0;
        if(!v->ResizeViewport(BLIT_HardwarePaint,state->width,state->height,4))throw std::runtime_error("Game viewport resize failed");
        state->gpu=gameGPUCreate(v->GetWindow(),adapter,state->width,state->height);
        if(state->benchmark)gameGPUEnableTiming(state->gpu);
        GLog->Logf(TEXT("[DeusExVR] Graphics adapter: %hs"),gameGPUAdapterName(state->gpu));
        GRenderDevice=this;installHooks(state);installInputHook(state);installLoadHook(state);state->started=GetTickCount();
        GLog->Logf(TEXT("[DeusExVR] Native stereo ready: %dx%d, adapter %d, Home recenters"),state->width,state->height,adapter);
        return 1;
    }catch(const std::exception& e){GLog->Logf(TEXT("[DeusExVR] Init failed: %hs"),e.what());delete state;state=nullptr;active=nullptr;return 0;}
}
UBOOL UVRRenderDevice::SetRes(INT x,INT y,INT bytes,UBOOL fullscreen){return state && x==state->width && y==state->height && bytes==4 && !fullscreen;}
void UVRRenderDevice::Lock(FPlane,FPlane,FPlane,DWORD,BYTE*,INT*){
    if(!state)return;
    if(state->simVisual&&(state->frames==300||state->frames==600||state->frames==900)){
        state->requestedResolution=state->frames==300?1440:state->frames==600?1920:960;
        state->requestedResolutionHeight=state->requestedResolution;
        state->hudRatio=state->frames==600?1.5f:1.2f;state->uiPoint=state->frames!=600;state->visualDirty=true;
    }
    if(state->simVisual&&(state->frames==1050||state->frames==1200||state->frames==1350)){
        auto p=state->frames==1050?seated::EyeResolution{2844,2900}:state->frames==1200?seated::EyeResolution{3200,3200}:seated::EyeResolution{2400,2400};
        state->requestedResolution=p.width;state->requestedResolutionHeight=p.height;state->visualDirty=true;
    }
    if(state->visualDirty){state->visualDirty=false;
        try{gameGPUResizeEyes(state->gpu,state->requestedResolution,state->requestedResolutionHeight);state->eyeResolution=state->requestedResolution;state->eyeResolutionHeight=state->requestedResolutionHeight;}
        catch(const std::exception& e){state->requestedResolution=state->eyeResolution;state->requestedResolutionHeight=state->eyeResolutionHeight;GLog->Logf(TEXT("[DeusExVR] Eye resize rejected: %hs"),e.what());}
        state->hudWidth=state->hudDistance*state->hudRatio;gameGPUUIFilter(state->gpu,state->uiPoint);
        gameGPUUIBrightness(state->gpu,state->uiBrightness);
        wchar_t status[192];swprintf_s(status,L"VR: %d px/eye (%dx%d), HUD %d%%, item text %d%%, UI %s %d%%, %dcm",state->eyeResolution,state->eyeResolution,state->eyeResolutionHeight,static_cast<int>(std::lround(state->hudRatio*100)),static_cast<int>(std::lround(state->targetTextScale*100)),state->uiPoint?L"point":L"linear",static_cast<int>(std::lround(state->uiBrightness*100)),static_cast<int>(std::lround(state->hudDistance/.48f)));
        GLog->Logf(TEXT("[DeusExVR] Visual settings: %s"),status);
        if(state->frames>120)Viewport->Actor->eventClientMessage(FString(status),NAME_None,0);
        if(!state->simVisual){wchar_t value[32];swprintf_s(value,L"%d",state->eyeResolution);WritePrivateProfileStringW(L"DeusExVR",L"EyeResolution",value,state->iniPath);
            swprintf_s(value,L"%d",state->eyeResolutionHeight);WritePrivateProfileStringW(L"DeusExVR",L"EyeResolutionHeight",value,state->iniPath);
            swprintf_s(value,L"%d",static_cast<int>(std::lround(state->targetTextScale*100)));WritePrivateProfileStringW(L"DeusExVR",L"TargetTextPercent",value,state->iniPath);
            swprintf_s(value,L"%d",static_cast<int>(std::lround(state->hudRatio*100)));WritePrivateProfileStringW(L"DeusExVR",L"HudWidthPercent",value,state->iniPath);
            WritePrivateProfileStringW(L"DeusExVR",L"UIPointFilter",state->uiPoint?L"1":L"0",state->iniPath);}
        if(!state->simVisual){wchar_t value[32];swprintf_s(value,L"%d",static_cast<int>(std::lround(state->uiBrightness*100)));WritePrivateProfileStringW(L"DeusExVR",L"UIBrightnessPercent",value,state->iniPath);
            swprintf_s(value,L"%d",static_cast<int>(std::lround(state->hudDistance/.48f)));WritePrivateProfileStringW(L"DeusExVR",L"HudDistanceCm",value,state->iniPath);}
        GLog->Logf(TEXT("[DeusExVR] Comfort: UI brightness=%d%% panelDistance=%dcm"),static_cast<int>(std::lround(state->uiBrightness*100)),static_cast<int>(std::lround(state->hudDistance/.48f)));
        if(!state->simVisual){wchar_t value[24];swprintf_s(value,L"%d",(int)state->hudDownDegrees);WritePrivateProfileStringW(L"DeusExVR",L"HudDownDegrees",value,state->iniPath);
            swprintf_s(value,L"%d",(int)state->menuDownDegrees);WritePrivateProfileStringW(L"DeusExVR",L"MenuDownDegrees",value,state->iniPath);
            swprintf_s(value,L"%d",(int)std::lround(state->viewModelScale*100));WritePrivateProfileStringW(L"DeusExVR",L"ViewModelScalePercent",value,state->iniPath);}
        GLog->Logf(TEXT("[DeusExVR] UI placement: HUD down=%.0f deg, menus down=%.0f deg"),state->hudDownDegrees,state->menuDownDegrees);
        GLog->Logf(TEXT("[DeusExVR] First-person hand/weapon scale=%d%%"),(int)std::lround(state->viewModelScale*100));
    }
    if(!state->normalizedViewport){
        state->normalizedViewport=true;
        if(Viewport->SizeX!=state->width || Viewport->SizeY!=state->height){
            Viewport->ResizeViewport(BLIT_HardwarePaint,state->width,state->height,4);
            GLog->Logf(TEXT("[DeusExVR] Normalized game viewport to %dx%d"),Viewport->SizeX,Viewport->SizeY);
        }
    }
    bool valid=false;
    if(state->desktopSimulation){simulationPose(state);valid=true;}
    else{vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount]{};auto result=vr::VRCompositor()->WaitGetPoses(poses,vr::k_unMaxTrackedDeviceCount,nullptr,0);state->pose=poses[0];valid=result==0&&poses[0].bPoseIsValid&&poses[0].bDeviceIsConnected&&poses[0].eTrackingResult==vr::TrackingResult_Running_OK;}
    if(valid!=state->tracking)GLog->Logf(TEXT("[DeusExVR] Tracking %s"),valid?TEXT("valid"):TEXT("lost"));
    state->tracking=valid;state->haveCamera=false;state->haveEyeViews=false;
    if(state->vr&&valid)for(int e=0;e<2;++e){
        state->vr->GetProjectionRaw(static_cast<vr::EVREye>(e),&state->tangents[e][0],&state->tangents[e][1],&state->tangents[e][2],&state->tangents[e][3]);
        state->eyeToHead[e]=state->vr->GetEyeToHeadTransform(static_cast<vr::EVREye>(e));
    }
    state->crosshairWanted=false;state->reticleRequested=false;state->scopeReady=false;
    if(state->loading||state->inputWaitingForWorld){const float black[]={0,0,0,1};gameGPUBegin(state->gpu,black);return;}
    state->nativeMenuOpen=windowStackCount(propertyObject(Viewport->Actor,TEXT("rootWindow")))>0;
    auto crosshairProperty=FindField<UBoolProperty>(Viewport->Actor->GetClass(),TEXT("bCrosshairVisible"));
    if(crosshairProperty){
        auto p=crosshairProperty;
        if(p->Offset>=0 && p->Offset+static_cast<INT>(sizeof(DWORD))<=Viewport->Actor->GetClass()->PropertiesSize){auto bits=(const DWORD*)((BYTE*)Viewport->Actor+p->Offset);state->crosshairWanted=(*bits&p->BitMask)!=0;}
    }
    const HWND window=(HWND)Viewport->GetWindow(),foreground=GetForegroundWindow();
    const bool focused=foreground==window || foreground==GetAncestor(window,GA_ROOT);
    const SHORT key=focused?GetAsyncKeyState(VK_HOME):0;
    bool down=(key&0x8000)!=0;
    if(valid && (!state->anchor.ready || state->recenterRequested || (key&1) || (down&&!state->recenterDown))){state->anchor.recenter(col(state->pose.mDeviceToAbsoluteTracking,3),col(state->pose.mDeviceToAbsoluteTracking,2));state->recenterRequested=false;GLog->Log(TEXT("[DeusExVR] Seated origin recentered"));}
    state->recenterDown=down;
    installFrameHudHook(state);
    installFrameTargetHook(state);
    if(state->benchmark)QueryPerformanceCounter(&state->cpuRenderStart);
    const float black[]={0,0,0,1};gameGPUBegin(state->gpu,black);
}
void UVRRenderDevice::Unlock(UBOOL blit){
    if(!state)return;
    restoreFrameHudHook(state);
    restoreFrameTargetHook(state);
    try{
        if(state->tracking&&!state->menu.open)drawAimReticle(state);
        if(state->tracking&&state->menu.open)drawControlMenu(state);
        if(!state->tracking){const float black[]={0,0,0,1};gameGPUBegin(state->gpu,black);}
        if(gameGPUFinish(state->gpu,!state->desktopSimulation,blit!=0))++state->submittedFrames;
        if(state->benchmark&&state->frames>300&&state->currentLevel){LARGE_INTEGER end;QueryPerformanceCounter(&end);double gpuMs=0;uint64_t sample=0;
            if(gameGPUTiming(state->gpu,gpuMs,sample))fprintf(state->timingAudit,"%llu,%hs,%d,%d,%.6f,%.6f,%llu\n",static_cast<unsigned long long>(state->frames),objectName(state->currentLevel->GetOuter()).c_str(),state->eyeResolution,state->eyeResolutionHeight,1000.*double(end.QuadPart-state->cpuRenderStart.QuadPart)/double(state->cpuFrequency.QuadPart),gpuMs,static_cast<unsigned long long>(sample));}
        ++state->frames;
        if(state->simLoadSlot>=0&&state->simLoadRemaining>0&&state->frames>state->simLoadNextFrame){state->simLoadIssued=true;--state->simLoadRemaining;state->simLoadNextFrame=state->frames+300;
            wchar_t command[64];swprintf_s(command,L"LoadGame %d",state->simLoadSlot);GLog->Logf(TEXT("[DeusExVR] Save load test: %s, grip held"),command);
            state->viewport->Exec(command,*GLog);
        }
        auditAim(state);
        setupDiagnosticScene(state);
        if(state->captureFrame>0 && state->frames==static_cast<uint64_t>(state->captureFrame)){gameGPUCapture(state->gpu,"DeusExVR-capture");GLog->Log(TEXT("[DeusExVR] Captured both eyes"));}
        if(state->frames%300==0)GLog->Logf(TEXT("[DeusExVR] Frames=%I64u stereoWorld=%I64u camera=%I64u world=%I64u draws=%I64u textures=%d"),state->frames,state->stereoFrames,state->masterCalls,state->worldCalls,state->drawCalls,(int)state->textures.size());
        if(state->frames%300==0)GLog->Logf(TEXT("[DeusExVR] HUD plane=%I64u nativeCrosshairSuppressed=%I64u inputTicks=%I64u stickActive=%I64u moved=%I64u"),state->hudPlaneDraws,state->legacyCrosshairSuppressed,state->inputHookCalls,state->stickActiveTicks,state->moveAppliedTicks);
        if(state->frames%300==0)GLog->Logf(TEXT("[DeusExVR] Item HUD hookFrames=%I64u drawEvents=%I64u eyeTiles=%I64u labelTiles=%I64u"),state->targetHudHookFrames,state->targetDrawEvents,state->targetHudDraws,state->targetLabelTiles);
        if(!state->startMapRequested && state->startMap[0] && state->frames>=120){
            state->startMapRequested=true;
            // Map travel is requested after frame submission, outside world traversal.
            wchar_t command[160];swprintf_s(command,L"open %s",state->startMap);
            GLog->Logf(TEXT("[DeusExVR] Requesting test map: %s"),state->startMap);
            state->viewport->GetOuterUClient()->Engine->Exec(command,*GLog);
        }
        if(state->vr){vr::VREvent_t event{};while(state->vr->PollNextEvent(&event,sizeof(event))){
            if(event.eventType==vr::VREvent_Quit){state->vr->AcknowledgeQuit_Exiting();appRequestExit(0);}
            // Poses use the standing universe, so follow SteamVR's recenter explicitly.
            if(state->questControls&&(event.eventType==vr::VREvent_SeatedZeroPoseReset||event.eventType==vr::VREvent_StandingZeroPoseReset))state->recenterRequested=true;
        }}
        if(state->testSeconds>0 && GetTickCount()-state->started>static_cast<DWORD>(state->testSeconds)*1000)appRequestExit(0);
    }catch(const std::exception& e){GLog->Logf(TEXT("[DeusExVR] Render error: %hs"),e.what());appRequestExit(0);}
}
void UVRRenderDevice::Exit(){if(state){GLog->Logf(TEXT("[DeusExVR] Exit frames=%I64u stereoWorld=%I64u submittedStereo=%I64u desktopSimulation=%d auditRows=%d aimMutations=%I64u cameraMathError=%.6f targetHudHookFrames=%I64u targetHudDraws=%I64u"),state->frames,state->stereoFrames,state->submittedFrames,state->desktopSimulation?1:0,state->auditRows,state->aimMutationViolations,state->cameraMathError,state->targetHudHookFrames,state->targetHudDraws);delete state;state=nullptr;active=nullptr;}}
void UVRRenderDevice::DrawComplexSurface(FSceneNode* frame,FSurfaceInfo& surface,FSurfaceFacet& facet){
    if(!state)return;
    auto diffuse=texture(state,surface.Texture,(surface.PolyFlags&PF_Masked)!=0);auto lm=texture(state,surface.LightMap);
    auto& verts=state->scratchVertices;verts.clear();
    for(auto poly=facet.Polys;poly;poly=poly->Next){for(int i=2;i<poly->NumPts;++i){const int index[]={0,i-1,i};for(int n:index){
        // Polygon points and mapping planes are supplied in the same view space.
        const FVector point=poly->Pts[n]->Point;const FVector relative=point-facet.MapCoords.Origin;
        const float u=relative|facet.MapCoords.XAxis,v=relative|facet.MapCoords.YAxis;auto info=surface.Texture;
        auto vert=vertex(state,frame,point,info?(u-info->Pan.X)/(info->UScale*info->USize):0,info?(v-info->Pan.Y)/(info->VScale*info->VSize):0,FPlane(1,1,1,1));
        info=surface.LightMap;if(info){vert.lu=(u-info->Pan.X+info->UScale*0.5f)/(info->UScale*info->USize);vert.lv=(v-info->Pan.Y+info->VScale*0.5f)/(info->VScale*info->VSize);}
        verts.push_back(vert);
    }}}
    gameGPUDraw(state->gpu,state->eye,verts.data(),static_cast<int>(verts.size()),diffuse,lm,surface.PolyFlags,state->eye<0);++state->drawCalls;
}
void UVRRenderDevice::DrawGouraudPolygon(FSceneNode* frame,FTextureInfo& info,FTransTexture** pts,int count,DWORD flags,FSpanBuffer*){
    if(!state||!state->tracking)return;
    const int previousEye=state->eye;
    if(previousEye<0&&!state->haveEyeViews)return;
    if(previousEye<0)++state->postWorldMeshes;
    const bool equippedWeapon=state->renderingWeapon;
    if(equippedWeapon)++state->weaponMeshDraws;
    auto material=texture(state,&info,(flags&PF_Masked)!=0);
    for(int e=previousEye<0?0:previousEye;e<(previousEye<0?2:previousEye+1);++e){
        state->eye=e;auto& verts=state->scratchVertices;verts.clear();
        for(int i=2;i<count;++i){const int index[]={0,i-1,i};for(int n:index){auto p=pts[n];auto light=p->Light;light.W=1;FVector point=p->Point;
            // First-person meshes can be drawn after DrawWorld, using the body camera.
            if((previousEye<0&&state->haveEyeViews)||(equippedWeapon&&previousEye>=0)){
                auto world=point.TransformPointBy(frame->Uncoords);
                if(equippedWeapon&&state->renderingActor)world=state->renderingActor->Location+(world-state->renderingActor->Location)*state->viewModelScale;
                point=world.TransformPointBy(state->eyeCoords[e]);
            }
            auto v=vertex(state,frame,point,p->U/(info.UScale*info.USize),p->V/(info.VScale*info.VSize),light);v.fr=p->Fog.X;v.fg=p->Fog.Y;v.fb=p->Fog.Z;v.fa=p->Fog.W;verts.push_back(v);}}
        gameGPUDraw(state->gpu,e,verts.data(),static_cast<int>(verts.size()),material,nullptr,flags,false);++state->drawCalls;
    }
    state->eye=previousEye;
}
// Keep the size and colour of the game's accuracy brackets, but centre them on the
// aim point.
static bool drawAimBracket(GameState* s,FSceneNode* frame,FTextureInfo& info,const TCHAR* name,float x,float y,float xl,float yl,const FPlane& color,DWORD flags){
    if(!s->augDrawPass||!s->augWindow||s->eye>=0||!s->haveEyeViews||_wcsicmp(name,TEXT("Solid"))!=0)return false;
    const float width=floatProperty(s->augWindow,TEXT("width")),height=floatProperty(s->augWindow,TEXT("height"));if(width<=0||height<=0)return false;
    const float unit=frame->FX/width,centreX=(floorf(width*.5f)-.5f)*unit,centreY=(floorf(height*.5f)-.5f)*unit;
    if(!seated::accuracyBracket(x,y,xl,yl,centreX,centreY,unit,floatProperty(s->augWindow,TEXT("corner"))))return false;
    if(s->menu.open)return true;
    auto material=texture(s,&info,(flags&PF_Masked)!=0);const float angle=s->hudWidth/s->hudDistance/frame->FX;
    const int idx[]={0,1,2,0,2,3};
    for(int e=0;e<2;++e){
        const auto target=seated::projectTarget(s->eyeCameras[e],plain(s->aimPoint),s->tangents[e]);if(!target.visible)continue;
        // Lines thinner than a pixel would flicker as the aim moves.
        const auto& t=s->tangents[e];const float growX=Max(0.f,1.5f*fabsf(t[1]-t[0])/(s->width*angle)-xl)*.5f,growY=Max(0.f,1.5f*fabsf(t[3]-t[2])/(s->height*angle)-yl)*.5f;
        const float xx[]={x-growX,x+xl+growX,x+xl+growX,x-growX},yy[]={y-growY,y-growY,y+yl+growY,y+yl+growY};
        GameVertex vertices[6]{};for(int i=0;i<6;++i){const int n=idx[i];auto& out=vertices[i];
            const auto point=seated::besideTarget(target,(xx[n]-centreX)*angle,(yy[n]-centreY)*angle,s->tangents[e]);
            out.x=point.x;out.y=point.y;out.w=1;out.u=out.v=.5f;out.r=color.X;out.g=color.Y;out.b=color.Z;out.a=1;
        }gameGPUDraw(s->gpu,e,vertices,6,material,nullptr,flags,true);
    }
    return true;
}
void UVRRenderDevice::DrawTile(FSceneNode* frame,FTextureInfo& info,FLOAT x,FLOAT y,FLOAT xl,FLOAT yl,FLOAT u,FLOAT v,FLOAT ul,FLOAT vl,FSpanBuffer*,FLOAT z,FPlane color,FPlane fog,DWORD flags){
    if(!state||!state->tracking)return;
    // Modulated tiles scale the scene by their texture alone. The game leaves the
    // tile color black before drawing scope and binocular glass.
    if(flags&PF_Modulated)color=FPlane(1,1,1,1);
    const TCHAR* name=info.Texture?info.Texture->GetName():TEXT("None");
    if(state->eye==2&&z<=1.01f)return;
    if(drawScopeTile(state,frame,info,name,x,y,xl,yl,u,v,ul,vl,color,flags))return;
    if(state->loggedTiles.size()<64&&state->loggedTiles.emplace(info.CacheID,true).second)
        GLog->Logf(TEXT("[DeusExVR] Tile texture=%s z=%.3f eye=%d rect=(%.1f,%.1f,%.1f,%.1f)"),name,z,state->eye,x,y,xl,yl);
    // The native crosshair is screen-space. Keep only the stereo trace reticle;
    // scope/binocular textures have separate names and remain visible.
    if(_wcsicmp(name,TEXT("CrossSquare"))==0||_wcsicmp(name,TEXT("Crosshairs"))==0){++state->legacyCrosshairSuppressed;state->reticleRequested=true;return;}
    if(drawAimBracket(state,frame,info,name,x,y,xl,yl,color,flags))return;
    if(state->frobDrawPass&&state->haveEyeViews){
        auto selected=objectProperty(state->viewport->Actor,TEXT("FrobTarget"));if(!selected)return;
        // First sixteen Solid tiles: native bracket arms and their shadows.
        // Scale the subsequent information panel as a group, not each glyph.
        if(_wcsicmp(name,TEXT("Solid"))==0&&state->frobSolidTiles<16)++state->frobSolidTiles;
        else if(state->frobSolidTiles>=16){
            if(!state->labelAnchorReady){state->labelAnchorX=x;state->labelAnchorY=y;state->labelAnchorReady=true;}
            x=state->labelAnchorX+(x-state->labelAnchorX)*state->targetTextScale;
            y=state->labelAnchorY+(y-state->labelAnchorY)*state->targetTextScale;
            xl*=state->targetTextScale;yl*=state->targetTextScale;++state->targetLabelTiles;
        }
        const float depth=Max(1.f,(selected->Location-frame->Coords.Origin)|frame->Coords.ZAxis);
        const float xx[]={x,x+xl,x+xl,x},yy[]={y,y,y+yl,y+yl};
        const float uu[]={u,u+ul,u+ul,u},vv[]={v,v,v+vl,v+vl};const int idx[]={0,1,2,0,2,3};
        auto material=texture(state,&info,(flags&PF_Masked)!=0);
        for(int e=0;e<2;++e){GameVertex vertices[6]{};for(int i=0;i<6;++i){int n=idx[i];
            FVector source((xx[n]-frame->FX2)*depth*frame->RProj.Z,(yy[n]-frame->FY2)*depth*frame->RProj.Z,depth);
            auto point=source.TransformPointBy(frame->Uncoords).TransformPointBy(state->eyeCoords[e]);
            auto clip=seated::projectUnrealView(plain(point),state->tangents[e]);auto& out=vertices[i];
            out.x=clip.x;out.y=clip.y;out.z=clip.w*.5f;out.w=clip.w;out.u=uu[n]/info.USize;out.v=vv[n]/info.VSize;
            out.r=color.X;out.g=color.Y;out.b=color.Z;out.a=1;
        }gameGPUDraw(state->gpu,e,vertices,6,material,nullptr,flags,true);++state->targetHudDraws;}
        return;
    }
    if(z<=1.01f&&(state->eye>=0||state->haveEyeViews)){
        const float xx[]={x,x+xl,x+xl,x},yy[]={y,y,y+yl,y+yl};
        const float uu[]={u,u+ul,u+ul,u},vv[]={v,v,v+vl,v+vl};const int idx[]={0,1,2,0,2,3};
        auto material=texture(state,&info,(flags&PF_Masked)!=0);
        const int previousEye=state->eye;
        for(int e=previousEye<0?0:previousEye;e<(previousEye<0?2:previousEye+1);++e){GameVertex vertices[6]{};
            for(int i=0;i<6;++i){int n=idx[i];
                const auto point=seated::hudEyePoint(orientation(state->eyeToHead[e]),col(state->eyeToHead[e],3),xx[n]/frame->FX,yy[n]/frame->FY,state->hudDistance,state->hudWidth,state->hudWidth*frame->FY/frame->FX,state->nativeMenuOpen?state->menuDownDegrees:state->hudDownDegrees);
                const auto clip=seated::projectUnrealView(point,state->tangents[e]);
                auto& out=vertices[i];out.x=clip.x;out.y=clip.y;out.z=clip.w*.5f;out.w=clip.w;
                out.u=uu[n]/info.USize;out.v=vv[n]/info.VSize;out.r=color.X;out.g=color.Y;out.b=color.Z;out.a=1;
            }
            gameGPUDraw(state->gpu,e,vertices,6,material,nullptr,flags,true);++state->hudPlaneDraws;
        }return;
    }
    if(state->targetHudPass&&!state->renderingWeapon&&(state->eye>=0||state->haveEyeViews)){
        const auto sourceForward=frame->Coords.ZAxis;
        const float depth=Max(1.f,(state->aimPoint-frame->Coords.Origin)|sourceForward);
        const float xx[]={x,x+xl,x+xl,x},yy[]={y,y,y+yl,y+yl};
        const float uu[]={u,u+ul,u+ul,u},vv[]={v,v,v+vl,v+vl};const int idx[]={0,1,2,0,2,3};
        auto material=texture(state,&info,(flags&PF_Masked)!=0);
        const int previousEye=state->eye;
        for(int e=previousEye<0?0:previousEye;e<(previousEye<0?2:previousEye+1);++e){GameVertex vertices[6]{};for(int i=0;i<6;++i){int n=idx[i];
            FVector p((xx[n]-frame->FX2)*depth*frame->RProj.Z,(yy[n]-frame->FY2)*depth*frame->RProj.Z,depth);
            p=p.TransformPointBy(frame->Uncoords).TransformPointBy(state->eyeCoords[e]);auto clip=seated::projectUnrealView(plain(p),state->tangents[e]);
            auto& vtx=vertices[i];vtx.x=clip.x;vtx.y=clip.y;vtx.z=clip.w*0.5f;vtx.w=clip.w;vtx.u=uu[n]/info.USize;vtx.v=vv[n]/info.VSize;vtx.r=color.X;vtx.g=color.Y;vtx.b=color.Z;vtx.a=1;
        }gameGPUDraw(state->gpu,e,vertices,6,material,nullptr,flags,true);++state->targetHudDraws;}
        return;
    }
    const float xx[]={x,x+xl,x+xl,x},yy[]={y,y,y+yl,y+yl};const float uu[]={u,u+ul,u+ul,u},vv[]={v,v,v+vl,v+vl};GameVertex vertices[6]{};const int idx[]={0,1,2,0,2,3};color.W=1;
    for(int i=0;i<6;++i){int n=idx[i];FVector p(xx[n],yy[n],z);if(state->eye>=0)p=FVector((xx[n]-frame->FX2)*z*frame->RProj.Z,(yy[n]-frame->FY2)*z*frame->RProj.Z,z);
        vertices[i]=vertex(state,frame,p,uu[n]/info.USize,vv[n]/info.VSize,color);vertices[i].fr=fog.X;vertices[i].fg=fog.Y;vertices[i].fb=fog.Z;vertices[i].fa=fog.W;}
    gameGPUDraw(state->gpu,state->eye,vertices,6,texture(state,&info,(flags&PF_Masked)!=0),nullptr,flags,state->eye<0);++state->drawCalls;
}
