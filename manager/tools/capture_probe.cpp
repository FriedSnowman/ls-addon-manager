// Invokes only the user's original LS DLL, against this process's animated test window.
// No game or installation is modified. Explicit path required; runs for eight seconds.
#include "src/core/d3d11_hook.h"
#include "src/core/real_frame_hook.h"
#include "src/host/host_impl.h"
#include "src/log/logger.h"
#include "eam/shader_identity.h"
#include "eam/addon_exports.h"
#include "src/host/metrics.h"
#include "imgui.h"
#include <filesystem>
#include <windows.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include <bcrypt.h>
#include <cstdio>
#include <map>
#include <string>
#include <wrl/client.h>
#include <vector>
#include <algorithm>
#include "pacing_probe.h"
#include "probe_grid.h"
using Microsoft::WRL::ComPtr;
namespace {
bool NeuralFrame(const EamRealFrame&,void*);
bool NeuralWrite(const EamRealFrame&,EamFrameWrite&,void*);
struct ProbeHost:eam::HostImpl {
    bool neural=false;
    EamRealFrameCallback callback=nullptr;void* user=nullptr;
    EamRealFrameWriter writer=nullptr;
    bool SetRealFrameWriter(EamRealFrameWriter cb,void* data=nullptr) override {
        if(!cb){const bool result=HostImpl::SetRealFrameWriter(nullptr);writer=nullptr;user=nullptr;return result;}
        writer=cb;user=data;volatile bool installed=HostImpl::SetRealFrameWriter(NeuralWrite);return installed;
    }
    bool SetRealFrameCallback(EamRealFrameCallback cb,void* data=nullptr) override {
        if(!neural)return HostImpl::SetRealFrameCallback(cb,data);
        if(!cb){const bool result=HostImpl::SetRealFrameCallback(nullptr);callback=nullptr;user=nullptr;return result;}
        callback=cb;user=data;volatile bool installed=HostImpl::SetRealFrameCallback(NeuralFrame);return installed;
    }
    void RequireRealFrameProcessing(bool required) override {
        HostImpl::RequireRealFrameProcessing(required);
        volatile bool applied=RealFrameRequired();(void)applied;
    }
} host;
bool verifyNeural=true;
unsigned neuralAccepted=0,neuralEdited=0;
unsigned outputWrites=0,historyWrites=0,unchangedFrames=0;
unsigned fg4Inputs=0,fg4HistoryChecks=0;
ID3D11Resource* expectedInput=nullptr; // borrowed, compared only during this dispatch
ComPtr<ID3D11Texture2D> resizedHistory;
ID3D11Resource* previousHistory=nullptr;
bool firstResizedPair=false;
std::map<ID3D11Resource*,std::vector<unsigned char>> neuralImages;
std::map<eam::ShaderSha256,unsigned> shaderIds;
unsigned passes=0,frame=0,realFrames=0,checked=0,failures=0,epochCount=0,epochFrames=0,clearedHistories=0;
bool firstInterpolation=true;
uint64_t lastEpoch=0;
bool markers=false;
std::map<ID3D11Resource*,unsigned> tags;
std::vector<unsigned char> Pixels(ID3D11DeviceContext* ctx,ID3D11Texture2D* texture) {
    D3D11_TEXTURE2D_DESC d{};texture->GetDesc(&d);ComPtr<ID3D11Device> device;ctx->GetDevice(&device);
    d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.MiscFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;if(FAILED(device->CreateTexture2D(&d,nullptr,&staging)))return {};
    ctx->CopyResource(staging.Get(),texture);D3D11_MAPPED_SUBRESOURCE map{};
    if(FAILED(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&map)))return {};
    const unsigned bpp=d.Format==DXGI_FORMAT_R16G16B16A16_FLOAT?8:4;
    std::vector<unsigned char> result(size_t(d.Width)*d.Height*bpp);
    for(unsigned y=0;y<d.Height;++y)memcpy(result.data()+size_t(y)*d.Width*bpp,(char*)map.pData+size_t(y)*map.RowPitch,size_t(d.Width)*bpp);
    ctx->Unmap(staging.Get(),0);return result;
}
// On the resize boundary WGC supplies the old size to a new-size history.
// Keep the actual result of LS's conversion for the next interpolation pair.
void Post(uint32_t,uint32_t,uint32_t,void*) {
    if(!resizedHistory)return;
    auto* ctx=static_cast<ID3D11DeviceContext*>(host.GetDispatchingContext());
    auto pixels=Pixels(ctx,resizedHistory.Get());
    if(pixels.empty())++failures;
    else if(markers)tags[resizedHistory.Get()]=pixels[0];
    else neuralImages[resizedHistory.Get()]=std::move(pixels);
    previousHistory=resizedHistory.Get();
    resizedHistory.Reset();
}
bool Identity(const EamRealFrame& f,void*) {
    if(pacing::enabled&&pacing::start)pacing::captures.push_back(pacing::Now()-pacing::start);
    if(lastEpoch!=f.epoch){lastEpoch=f.epoch;++epochCount;epochFrames=0;firstInterpolation=true;printf("Frame epoch %llu size %ux%u\n",f.epoch,f.width,f.height);}++epochFrames;
    auto* ctx=static_cast<ID3D11DeviceContext*>(f.context);auto* original=static_cast<ID3D11Texture2D*>(f.original);auto* out=static_cast<ID3D11Texture2D*>(f.output);
    if(realFrames++==0){const auto a=Pixels(ctx,original),b=Pixels(ctx,out);if(a.empty()||a!=b)++failures;else ++checked;}
    if(markers){ComPtr<ID3D11Device> d;ctx->GetDevice(&d);ComPtr<ID3D11UnorderedAccessView> view;if(FAILED(d->CreateUnorderedAccessView(out,nullptr,&view)))return false;
        const unsigned tag=unsigned(f.sequence%200)+20;const float colour[4]={tag/255.f,.25f,.5f,1};ctx->ClearUnorderedAccessViewFloat(view.Get(),colour);
        tags[original]=tag;tags[out]=tag;expectedInput=out;
    }
    return true;
}
bool NeuralFrame(const EamRealFrame& f,void*) {
    EamFrameWrite write;
    return NeuralWrite(f,write,nullptr);
}
bool NeuralWrite(const EamRealFrame& f,EamFrameWrite& write,void*) {
    if(lastEpoch!=f.epoch){
        lastEpoch=f.epoch;++epochCount;epochFrames=0;firstInterpolation=true;
        auto retained=neuralImages.extract(previousHistory);
        neuralImages.clear();
        if(retained)neuralImages.insert(std::move(retained));
        printf("NR epoch %llu %ux%u\n",f.epoch,f.width,f.height);
    }
    ++epochFrames;++realFrames;
    auto* ctx=static_cast<ID3D11DeviceContext*>(f.context);auto* original=static_cast<ID3D11Texture2D*>(f.original);auto* output=static_cast<ID3D11Texture2D*>(f.output);
    const auto before=verifyNeural?Pixels(ctx,original):std::vector<unsigned char>{};
    const double begin=pacing::Now();
    if(pacing::enabled&&pacing::start)pacing::captures.push_back(begin-pacing::start);
    bool result=host.writer?host.writer(f,write,host.user):host.callback&&host.callback(f,host.user);
    if(result) {
        ++neuralAccepted;
        if(write.destination==EamFrameDestination::History)++historyWrites;
        else if(write.destination==EamFrameDestination::Output)++outputWrites;
        else if(write.destination==EamFrameDestination::Original)++unchangedFrames;
    }
    if(pacing::enabled && begin-pacing::start>3)pacing::callbacks.push_back(1000*(pacing::Now()-begin));
    if(verifyNeural){
        const bool history=result&&write.historyUav&&write.destination==EamFrameDestination::History;
        const bool separate=result&&write.destination==EamFrameDestination::Output;
        const auto after=Pixels(ctx,original),enhanced=separate?Pixels(ctx,output):after;
        if(before.empty()||enhanced.empty()||(!history&&before!=after)||(!result&&host.RealFrameRequired())){++failures;puts("NR required-frame provenance failure");}else ++checked;
        if(result&&enhanced!=before)++neuralEdited;
        neuralImages[original]=result?enhanced:before;
        if(separate)neuralImages[output]=enhanced;
        expectedInput=separate?output:original;
    }
    return result;
}
bool Pre(uint32_t x,uint32_t y,uint32_t z,void*) {
    auto* ctx=static_cast<ID3D11DeviceContext*>(host.GetDispatchingContext());
    auto* cs=static_cast<ID3D11ComputeShader*>(host.GetCurrentComputeShader());
    eam::ShaderSha256 sha{};const bool known=eam::ReadShaderSha256(cs,sha);const unsigned id=known?shaderIds[sha]:0;
    const bool interpolate=id==256||id==404;
    const bool scaler=id==249||id==245||id==246;
    if((markers||(host.neural&&(host.callback||host.writer)&&verifyNeural))&&(id==255||id==401||interpolate||scaler)) {
        for(unsigned i=0;i<(interpolate?2u:1u);++i) {
            ComPtr<ID3D11ShaderResourceView> view;ctx->CSGetShaderResources(i,1,&view);
            if(!view){++failures;continue;}
            ComPtr<ID3D11Resource> r;view->GetResource(&r);
            const bool tracked=markers?tags.count(r.Get())!=0:neuralImages.count(r.Get())!=0;
            if(!tracked&&scaler)continue; // generated images also reach this stage
            ComPtr<ID3D11Texture2D> t;r.As(&t);
            const auto pixels=Pixels(ctx,t.Get());
            if(!tracked&&interpolate&&i==0&&((firstInterpolation&&epochFrames==1)||(id==404&&firstResizedPair))&&!pixels.empty()&&
               std::all_of(pixels.begin(),pixels.end(),[](unsigned char c){return c==0;})) {
                ++clearedHistories;continue; // cleared previous surface on resize
            }
            if(!tracked||pixels.empty()||(markers?pixels[0]!=tags.at(r.Get()):pixels!=neuralImages.at(r.Get()))) {
                ++failures;printf("Consumer mismatch shader=%u slot=%u tracked=%d\n",id,i,tracked);continue;
            }
            ++checked;
            if(id==404)++fg4HistoryChecks;
            if(id==401) {
                // LSFG 4 copies t0 into alternating u0 history surfaces. Track
                // each independently until shader 404 reads the pair.
                ComPtr<ID3D11UnorderedAccessView> uav;ctx->CSGetUnorderedAccessViews(0,1,&uav);
                if(!uav||r.Get()!=expectedInput){++failures;puts("Wrong LSFG 4 capture binding");continue;}
                ComPtr<ID3D11Resource> history;uav->GetResource(&history);
                ComPtr<ID3D11Texture2D> out;history.As(&out);
                D3D11_TEXTURE2D_DESC src{},dst{};t->GetDesc(&src);out->GetDesc(&dst);
                previousHistory=nullptr;
                firstResizedPair=src.Width!=dst.Width||src.Height!=dst.Height;
                if(firstResizedPair)resizedHistory=out;
                else if(markers)tags[history.Get()]=tags.at(r.Get());
                else neuralImages[history.Get()]=neuralImages.at(r.Get());
                expectedInput=nullptr;
                ++fg4Inputs;
            }
        }
        if(interpolate){firstInterpolation=false;firstResizedPair=false;}
    }
    if(passes++<(pacing::enabled?0u:host.neural?25u:900u)) {
        printf("pass %u shader %u groups %u %u %u",passes,id,x,y,z);
        for(unsigned i=0;i<8;++i){ComPtr<ID3D11ShaderResourceView> v;ctx->CSGetShaderResources(i,1,&v);if(!v)continue;ComPtr<ID3D11Resource> r;v->GetResource(&r);ComPtr<ID3D11Texture2D> t;r.As(&t);if(t){D3D11_TEXTURE2D_DESC d{};t->GetDesc(&d);printf(" t%u=%p/%ux%u/f%u/m%u",i,t.Get(),d.Width,d.Height,d.Format,d.MiscFlags);if(passes==1)printf("/mips%u/array%u/samples%u/bind%u",d.MipLevels,d.ArraySize,d.SampleDesc.Count,d.BindFlags);}}
        for(unsigned i=0;i<8;++i){ComPtr<ID3D11UnorderedAccessView> v;ctx->CSGetUnorderedAccessViews(i,1,&v);if(!v)continue;ComPtr<ID3D11Resource> r;v->GetResource(&r);ComPtr<ID3D11Texture2D> t;r.As(&t);if(t){D3D11_TEXTURE2D_DESC d{};t->GetDesc(&d);printf(" u%u=%p/%ux%u/f%u/m%u",i,t.Get(),d.Width,d.Height,d.Format,d.MiscFlags);if(passes==1)printf("/mips%u/array%u/samples%u/bind%u",d.MipLevels,d.ArraySize,d.SampleDesc.Count,d.BindFlags);}}
        puts("");
    }
    return false;
}
BOOL CALLBACK Resource(HMODULE module,LPCWSTR type,LPWSTR name,LONG_PTR) {
    if(reinterpret_cast<uintptr_t>(name)>65535)return TRUE;
    HRSRC r=FindResourceW(module,name,type);DWORD n=SizeofResource(module,r);
    const void* bytes=LockResource(LoadResource(module,r));
    if(n>=4&&!memcmp(bytes,"DXBC",4)) { eam::ShaderSha256 sha{};BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,(PUCHAR)bytes,n,sha.data(),32);shaderIds[sha]=static_cast<unsigned>(reinterpret_cast<uintptr_t>(name)); }
    return TRUE;
}
void __stdcall Status(int value,HWND window,int iw,int ih,int ow,int oh,uint8_t resized,float scale,int error) { printf("LS status %d hwnd=%p in=%dx%d out=%dx%d scale=%g error=%d\n",value,window,iw,ih,ow,oh,scale,error); }
LRESULT CALLBACK Window(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_PAINT){PAINTSTRUCT ps{};HDC dc=BeginPaint(w,&ps);RECT r;GetClientRect(w,&r);FillRect(dc,&r,(HBRUSH)GetStockObject(BLACK_BRUSH));
        for(int y=0;y<480;y+=40)for(int x=0;x<640;x+=40){RECT tile{x+(int)(frame%40),y,x+20+(int)(frame%40),y+20};HBRUSH b=CreateSolidBrush(RGB((x*3)%255,(y*5)%255,180));FillRect(dc,&tile,b);DeleteObject(b);}EndPaint(w,&ps);return 0;}
    return DefWindowProcW(w,msg,wp,lp);
}
using Apply=void(__fastcall*)(int,int,int,int,float,uint8_t,int,uint8_t,int,int,int,float,float,int,uint8_t,uint8_t,uint8_t,uint8_t,int,int,uint8_t,uint8_t,int,int,uint8_t,int,int,int,int,int,int,uint8_t,int);
}
int wmain(int argc,wchar_t** argv) {
    if(argc<2){puts("usage: eam_captureprobe <original LS DLL> [fg=1] [capture=WGC]\n"
                    "       eam_captureprobe --source [grid|offset]");return 2;}
    setvbuf(stdout,nullptr,_IONBF,0);SetProcessDPIAware();CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    const bool source = !wcscmp(argv[1], L"--source");
    const bool paced = pacing::Env("EAM_PROBE_PACING", 0) != 0;
    wchar_t patternEnv[32]{};
    const DWORD length = GetEnvironmentVariableW(L"EAM_PROBE_PATTERN", patternEnv, 32);
    const wchar_t* pattern = source && argc > 2 ? argv[2] : (length < 32 ? patternEnv : L"invalid");
    const bool comparison = *pattern != 0;
    const bool offset = !wcscmp(pattern, L"offset");
    if ((comparison && !offset && wcscmp(pattern, L"grid")) || (source && argc > 3)) {
        puts("Expected grid or offset for the capture pattern.");
        return 2;
    }
    if (comparison && paced) {
        puts("EAM_PROBE_PACING requires the moving bar. Disable it for grid comparisons.");
        return 2;
    }
    if (comparison) printf("Capture pattern: %ls\n", pattern);
    if(source) {
        WNDCLASSW wc{};wc.lpfnWndProc=comparison?DefWindowProcW:Window;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"EamCaptureProbeSource";RegisterClassW(&wc);
        const int sw = pacing::Env("EAM_PROBE_WIDTH", comparison ? 644 : 660);
        const int sh = pacing::Env("EAM_PROBE_HEIGHT", comparison ? 481 : 520);
        const int hz = pacing::Env("EAM_PROBE_HZ", comparison ? 30 : 60);
        if (sw <= 0 || sh <= 0 || hz <= 0 || (paced && sw <= 384)) return 2;
        const DWORD style = paced ? WS_POPUP : WS_OVERLAPPEDWINDOW;
        RECT bounds{0, 0, sw, sh};
        if (comparison && !AdjustWindowRect(&bounds, style, FALSE)) return 1;
        const wchar_t* title = !comparison ? L"LS capture pipeline source" :
            offset ? L"LS capture - fixed tile offsets" : L"LS capture - regular grid";
        HWND w=CreateWindowW(wc.lpszClassName,title,style|WS_VISIBLE,0,0,bounds.right-bounds.left,bounds.bottom-bounds.top,nullptr,nullptr,wc.hInstance,nullptr);
        if (!w) return 1;
        DXGI_SWAP_CHAIN_DESC sd{};sd.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;sd.BufferCount=2;sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sd.OutputWindow=w;sd.SampleDesc.Count=1;sd.Windowed=TRUE;sd.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;ComPtr<IDXGISwapChain> swap;
        if(FAILED(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&sd,&swap,&device,nullptr,&context)))return 1;
        ComPtr<ID3D11Texture2D> back;swap->GetBuffer(0,IID_PPV_ARGS(&back));ComPtr<ID3D11RenderTargetView> rt;device->CreateRenderTargetView(back.Get(),nullptr,&rt);ComPtr<ID3D11DeviceContext1> c1;context.As(&c1);
        ComPtr<ID3D11Texture2D> strip;
        if (comparison) {
            D3D11_TEXTURE2D_DESC desc{};
            back->GetDesc(&desc);
            if (desc.Width != unsigned(sw) || desc.Height != unsigned(sh)) {
                printf("Requested %dx%d client, got %ux%u\n", sw, sh, desc.Width, desc.Height);
                return 1;
            }
            const auto pixels = probe_grid::MakeStrip(
                offset ? probe_grid::Pattern::Offset : probe_grid::Pattern::Regular, sh);
            desc.Width = probe_grid::Period;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            D3D11_SUBRESOURCE_DATA initial{pixels.data(), desc.Width * 4, 0};
            if (FAILED(device->CreateTexture2D(&desc, &initial, &strip))) return 1;
            printf("Grid source %dx%d at %d Hz, %u px/frame\n", sw, sh, hz, probe_grid::Step);
        }
        pacing::Workload load;load.Init(device.Get());
        HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,2,TIMER_ALL_ACCESS);
        if (comparison && !timer) return 1;
        double next=pacing::Now();const double period=1.0/hz;
        const ULONGLONG until=GetTickCount64()+60000;
        while(IsWindow(w)&&GetTickCount64()<until){MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}++frame;
            load.Run(context.Get());
            if (comparison) {
                probe_grid::ForEachSpan(frame - 1, sw, [&](UINT src, UINT dst, UINT count) {
                    const D3D11_BOX box{src, 0, 0, src + count, UINT(sh), 1};
                    context->CopySubresourceRegion(back.Get(), 0, dst, 0, 0, strip.Get(), 0, &box);
                });
            } else {
                const float black[4]={0.02f,0.02f,0.02f,1};context->ClearRenderTargetView(rt.Get(),black);
                if(paced){const float white[4]={.95f,.95f,.95f,1};const int x=128+(frame*16)%unsigned(sw-384);D3D11_RECT bar{x,sh/4,x+96,sh*3/4};c1->ClearView(rt.Get(),white,&bar,1);}
                else for(int y=0;y<480;y+=40)for(int x=0;x<640;x+=40){D3D11_RECT tile{x+(int)(frame%40),y,x+20+(int)(frame%40),y+20};const float color[4]={(x%255)/255.f,(y%255)/255.f,0.7f,1};c1->ClearView(rt.Get(),color,&tile,1);}
            }
            swap->Present(0,0);
            if((paced||comparison)&&timer){next+=period;const double wait=next-pacing::Now();if(wait>0){LARGE_INTEGER due;due.QuadPart=-LONGLONG(wait*10000000);SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE);WaitForSingleObject(timer,1000);}else next=pacing::Now();}
            else Sleep(16);}
        if(timer)CloseHandle(timer);return 0;
    }
    HMODULE ls=LoadLibraryExW(argv[1],nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);if(!ls){printf("load failed %lu\n",GetLastError());return 1;}
    EnumResourceNamesW(ls,RT_RCDATA,Resource,0);
    RealFrameHook::VerifyRuntime(ls);
    D3D11Hook::Initialize(&host,ls);D3D11Hook::InstallDispatchHooks();host.SetPreDispatchCallback(Pre,nullptr);
    host.SetPostDispatchCallback(Post,nullptr);
    using Init=bool(__fastcall*)(decltype(&Status));using Activate=bool(__fastcall*)(HWND);using Stop=void(__fastcall*)();
    auto init=(Init)GetProcAddress(ls,"Init");auto activate=(Activate)GetProcAddress(ls,"Activate");auto stop=(Stop)GetProcAddress(ls,"UnInit");auto apply=(Apply)GetProcAddress(ls,"ApplySettings");
    if(!init||!activate||!stop||!apply)return 1;
    WNDCLASSW wc{};wc.lpfnWndProc=Window;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"EamCaptureProbe";RegisterClassW(&wc);
    wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,32768);std::wstring command=L"\""+std::wstring(exe)+L"\" --source";
    STARTUPINFOW startup{sizeof(startup)};PROCESS_INFORMATION child{};
    if(!CreateProcessW(exe,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&child))return 1;
    HWND window=nullptr;for(int i=0;i<100&&!window;++i){Sleep(20);window=FindWindowW(L"EamCaptureProbeSource",nullptr);if(window){DWORD owner=0;GetWindowThreadProcessId(window,&owner);if(owner!=child.dwProcessId)window=nullptr;}}if(!window)return 1;
    pacing::Install();
    printf("Init %d\n",init(Status));
    const auto runtime=RealFrameHook::GetDiagnostics().runtime;
    const int fg=argc>2?_wtoi(argv[2]):1,capture=argc>3?_wtoi(argv[3]):(runtime==EamLsRuntime::V322?1:0);
    const int scaling=argc>4?_wtoi(argv[4]):0;
    const bool hdr=argc>7&&_wtoi(argv[7])!=0;
    markers=argc>5&&_wtoi(argv[5])!=0;if(hdr&&markers)return 2;
    HMODULE addon=nullptr;AddonShutdown_t shutdown=nullptr;
    // Exercise standalone upscalers without silently installing an identity NR callback.
    const bool scalerOnly=pacing::Env("EAM_PROBE_SCALER_ONLY",0)!=0;
    host.neural=argc>9&&!scalerOnly;verifyNeural=argc<=11||_wtoi(argv[11])!=0;
    if(host.neural||argc>13){ImGui::CreateContext();ImGui::GetIO().IniFilename=nullptr;}
    if(host.neural) {
        if(markers)return 2;
        addon=LoadLibraryExW(argv[8],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!addon){printf("Addon load failed %lu\n",GetLastError());return 1;}
        auto initialize=reinterpret_cast<AddonInit_t>(GetProcAddress(addon,"AddonInitialize"));shutdown=reinterpret_cast<AddonShutdown_t>(GetProcAddress(addon,"AddonShutdown"));if(!initialize||!shutdown)return 1;
        auto model=std::filesystem::path(argv[9]).u8string();host.SetConfig("DLSSNR02","modelPath",model.c_str());host.SetConfig("DLSSNR02","enabled","1");
        if(argc>10){auto scale=std::to_string(_wtoi(argv[10]));host.SetConfig("DLSSNR02","scalePercent",scale.c_str());}
        if(argc>12){auto intensity=std::to_string(_wtof(argv[12]));host.SetConfig("DLSSNR02","intensity",intensity.c_str());}
        ImGuiMemAllocFunc alloc;ImGuiMemFreeFunc freeFn;void* user;ImGui::GetAllocatorFunctions(&alloc,&freeFn,&user);
        initialize(&host,ImGui::GetCurrentContext(),reinterpret_cast<void*>(alloc),reinterpret_cast<void*>(freeFn),user);
        auto panel=reinterpret_cast<AddonRenderSettings_t>(GetProcAddress(addon,"AddonRenderSettings"));
        if(panel){auto& io=ImGui::GetIO();io.DisplaySize=ImVec2(1280,900);io.DeltaTime=1.f/60;unsigned char* pixels;int fw,fh;io.Fonts->GetTexDataAsRGBA32(&pixels,&fw,&fh);ImGui::NewFrame();ImGui::Begin("NR test panel");panel();ImGui::End();ImGui::EndFrame();}
    } else if(!scalerOnly) host.SetRealFrameCallback(Identity);
    HMODULE scalerAddon=nullptr;AddonShutdown_t scalerShutdown=nullptr;std::string scalerId;
    if(argc>13) {
        scalerId=std::filesystem::path(argv[13]).stem().u8string();host.SetConfig(scalerId.c_str(),"scalerPerGame","0");host.SetConfig(scalerId.c_str(),"hotkeys","0");
        scalerAddon=LoadLibraryExW(argv[13],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!scalerAddon){printf("Scaler load failed %lu\n",GetLastError());return 1;}
        auto initialize=reinterpret_cast<AddonInit_t>(GetProcAddress(scalerAddon,"AddonInitialize"));scalerShutdown=reinterpret_cast<AddonShutdown_t>(GetProcAddress(scalerAddon,"AddonShutdown"));if(!initialize||!scalerShutdown)return 1;
        ImGuiMemAllocFunc alloc;ImGuiMemFreeFunc freeFn;void* user;ImGui::GetAllocatorFunctions(&alloc,&freeFn,&user);
        initialize(&host,ImGui::GetCurrentContext(),reinterpret_cast<void*>(alloc),reinterpret_cast<void*>(freeFn),user);
    }
    double nrStoppedAt=-1,scalerStoppedAt=-1,nrAcceptedAtScalerStop=0;
    RealFrameHook::SetSettings(fg,capture,scaling,hdr);
    apply(0,0,scaling,0,1.0f,0,0,0,fg,pacing::Env("EAM_PROBE_SIZE",0),0,2.0f,120.0f,pacing::Env("EAM_PROBE_FLOW",100),0,0,0,0,0,pacing::Env("EAM_PROBE_LATENCY",2),0,hdr,capture,pacing::Env("EAM_PROBE_QUEUE",1),0,0,0,0,0,0,0,0,0);
    SetForegroundWindow(window);printf("Activate %d\n",activate(window));
    const ULONGLONG start=GetTickCount64(),until=start+pacing::Env("EAM_PROBE_SECONDS",scalerAddon?24:8)*1000;bool changed=false;const int lifecycle=argc>6?_wtoi(argv[6]):0;
    while(GetTickCount64()<until){MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
        if(lifecycle&&!changed&&GetTickCount64()>start+(scalerAddon?15000:4000)){changed=true;
            if(lifecycle==1)SetWindowPos(window,nullptr,0,0,820,660,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            else if(lifecycle==3&&shutdown){shutdown();shutdown=nullptr;nrStoppedAt=eam::Metrics::Instance().Now();puts("NR stopped while upscaler remains active");}
            else if(lifecycle==4&&scalerShutdown){scalerShutdown();scalerShutdown=nullptr;scalerStoppedAt=eam::Metrics::Instance().Now();nrAcceptedAtScalerStop=eam::Metrics::Instance().Get("DLSSNR02","accepted",60).last();puts("Upscaler stopped while NR remains active");}
            else{printf("Toggle stop %d\n",activate(window));
                const auto pause=GetTickCount64()+500;while(GetTickCount64()<pause){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}Sleep(10);}
                SetForegroundWindow(window);RealFrameHook::SetSettings(fg,capture,scaling,hdr);printf("Toggle start %d\n",activate(window));}
        }Sleep(16);}
    printf("Frame support %u\n",(unsigned)host.GetRealFrameSupport());
    stop();
    if(EamDecodeFg(runtime,fg)==EamLsFg::Lsfg4&&(markers||(host.neural&&verifyNeural))) {
        printf("LSFG 4 verified inputs %u history checks %u\n",fg4Inputs,fg4HistoryChecks);
        if(fg4Inputs!=realFrames||!fg4HistoryChecks)++failures;
    }
    pacing::Report();
    if(host.neural)
        printf("NR handoff output %u direct history %u unchanged %u\n",outputWrites,historyWrites,unchangedFrames);
    if(host.neural){const auto status=eam::Metrics::Instance().GetStatus("DLSSNR02",60);printf("NR status: %s\n",status.text.c_str());for(const auto& series:eam::Metrics::Instance().Snapshot(60))if(series.addon=="DLSSNR02")printf("NR metric %s %.4f %s\n",series.key.c_str(),series.last(),series.unit.c_str());printf("NR accepted %u edited %u\n",neuralAccepted,neuralEdited);}
    if(scalerAddon){const char* key=scalerId=="FSR3UPSC"?"fsr_ms":scalerId=="XESSUPSC"?"xess_ms":"dlss_ms";auto metric=eam::Metrics::Instance().Get(scalerId,key,60);printf("Upscaler %s samples=%zu last=%.4f status=%s\n",scalerId.c_str(),metric.samples.size(),metric.last(),eam::Metrics::Instance().GetStatus(scalerId,60).text.c_str());if(metric.samples.empty()||(nrStoppedAt>=0&&metric.samples.back().t<nrStoppedAt+1))++failures;}
    if(scalerOnly){const auto d=RealFrameHook::GetDiagnostics();printf("Standalone diagnostics: dispatches=%llu captures=%llu callback=%u\n",d.dispatches,d.captures,host.HasRealFrameCallback()?1u:0u);if(!d.dispatches||d.captures||host.HasRealFrameCallback())++failures;}
    if(scalerStoppedAt>=0){auto metric=eam::Metrics::Instance().Get("DLSSNR02","accepted",60);printf("NR accepted after upscaler shutdown %.0f\n",metric.last()-nrAcceptedAtScalerStop);if(metric.samples.empty()||metric.samples.back().t<scalerStoppedAt+1||metric.last()<nrAcceptedAtScalerStop+30){++failures;puts("NR did not complete new work after upscaler shutdown");}}
    if(shutdown)shutdown();if(scalerShutdown)scalerShutdown();if(scalerAddon)FreeLibrary(scalerAddon);if(addon)FreeLibrary(addon);if(ImGui::GetCurrentContext())ImGui::DestroyContext();
    host.SetPreDispatchCallback(nullptr,nullptr);host.SetRealFrameCallback(nullptr);D3D11Hook::Shutdown();PostMessageW(window,WM_CLOSE,0,0);CloseHandle(child.hProcess);CloseHandle(child.hThread);printf("Total passes %u real frames %u verified %u failures %u epochs %u cleared histories %u\n",passes,realFrames,checked,failures,epochCount,clearedHistories);
    for(const auto& entry:eam::Logger::Instance().GetEntries())printf("[%s] %s\n",entry.source.c_str(),entry.message.c_str());
    return passes&&(scalerOnly?(scalerAddon!=nullptr):realFrames&&(checked||(host.neural&&!verifyNeural)))&&!failures&&((lifecycle!=1&&lifecycle!=2)||scalerOnly||epochCount>=2)&&(!host.neural||neuralAccepted>30)?0:1;
}
