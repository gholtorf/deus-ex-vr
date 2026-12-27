#pragma once
// Renderer-owned panel: no game packages or inventory layout changes.
struct ControlMenu {
    struct Item {std::wstring label,command;};
    std::vector<Item> items;
    bool open=false,dirty=true;
    int selected=0;
    DWORD nextStep=0;
    GameTexture* texture=nullptr;
    void load(const wchar_t* path){
        const wchar_t* labels[]={L"Reload",L"Put away item",L"Scope",L"Switch ammunition",L"Objectives",L"Augmentations screen",L"Skills screen",L"Flashlight (F12)",L"Augmentation F3",L"Augmentation F4",L"Augmentation F5",L"Augmentation F6",L"Augmentation F7",L"Augmentation F8",L"Augmentation F9",L"Augmentation F10",L"Augmentation F11",L"Deactivate all augmentations",L"Toggle laser",L"Quick save",L"Inventory",L"Main menu",L"Use mouse aiming"};
        const wchar_t* commands[]={L"ReloadWeapon",L"PutInHand",L"ToggleScope",L"SwitchAmmo",L"ShowGoalsWindow",L"ShowAugmentationsWindow",L"ShowSkillsWindow",L"ActivateAugmentation 9",L"ActivateAugmentation 0",L"ActivateAugmentation 1",L"ActivateAugmentation 2",L"ActivateAugmentation 3",L"ActivateAugmentation 4",L"ActivateAugmentation 5",L"ActivateAugmentation 6",L"ActivateAugmentation 7",L"ActivateAugmentation 8",L"DeactivateAllAugs",L"ToggleLaser",L"QuickSave",L"ShowInventoryWindow",L"ShowMainMenu",L"VRPOINTEROFF"};
        items.clear();int count=Max(1,Min(32,(int)GetPrivateProfileIntW(L"Menu",L"ItemCount",23,path)));
        for(int i=0;i<count;++i){wchar_t key[32],label[128],command[256];swprintf_s(key,L"Label%d",i);
            GetPrivateProfileStringW(L"Menu",key,i<23?labels[i]:L"Custom action",label,128,path);swprintf_s(key,L"Command%d",i);
            GetPrivateProfileStringW(L"Menu",key,i<23?commands[i]:L"ShowGoalsWindow",command,256,path);items.push_back({label,command});}
        selected=0;dirty=true;
    }
    void move(float x,float y){
        if(fabsf(x)<.55f&&fabsf(y)<.55f){nextStep=0;return;}
        const DWORD now=GetTickCount();if(nextStep&&static_cast<int>(now-nextStep)<0)return;
        int step=fabsf(x)>fabsf(y)?(x>0?6:-6):(y>0?-1:1);
        const int count=(int)items.size();selected=((selected+step)%count+count)%count;dirty=true;nextStep=now+260;
    }
    void release(){if(texture)gameGPUFreeTexture(texture);texture=nullptr;}
    void update(GameGPU* gpu){
        if(!dirty)return;dirty=false;release();
        constexpr int w=1280,h=960;BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        void* pixels=nullptr;HDC dc=CreateCompatibleDC(nullptr);HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
        if(!dc||!bitmap){if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);throw std::runtime_error("Control menu texture allocation failed");}
        auto previous=SelectObject(dc,bitmap);RECT all{0,0,w,h};auto bg=CreateSolidBrush(RGB(18,24,30));FillRect(dc,&all,bg);DeleteObject(bg);SetBkMode(dc,TRANSPARENT);
        auto text=[&](int x,int y,int size,const wchar_t* value,COLORREF color){SetTextColor(dc,color);auto font=CreateFontW(-size,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");auto old=SelectObject(dc,font);TextOutW(dc,x,y,value,(int)wcslen(value));SelectObject(dc,old);DeleteObject(font);};
        text(64,40,60,L"CONTROLS",RGB(220,230,235));
        const int first=selected/6*6;
        for(int r=0;r<6&&first+r<(int)items.size();++r){int index=first+r,y=160+r*100;
            if(index==selected){RECT line{40,y-8,w-40,y+80};auto brush=CreateSolidBrush(RGB(48,75,88));FillRect(dc,&line,brush);DeleteObject(brush);}
            text(72,y,46,items[index].label.c_str(),RGB(235,235,225));}
        text(64,795,34,L"Right stick: browse / left-right: page",RGB(190,200,205));
        text(64,845,34,L"Stick click or R2: select     Triangle: cancel",RGB(190,200,205));
        wchar_t status[80];swprintf_s(status,L"%d / %d   -   Gameplay continues",selected+1,(int)items.size());text(64,900,28,status,RGB(170,185,195));
        GdiFlush();std::vector<unsigned char> rgba((size_t)w*h*4);auto src=(unsigned char*)pixels;
        for(size_t i=0;i<(size_t)w*h;++i){rgba[i*4]=src[i*4+2];rgba[i*4+1]=src[i*4+1];rgba[i*4+2]=src[i*4];rgba[i*4+3]=255;}
        SelectObject(dc,previous);DeleteObject(bitmap);DeleteDC(dc);texture=gameGPUTexture(gpu,w,h,rgba.data());
    }
};
