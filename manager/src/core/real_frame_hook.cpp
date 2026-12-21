#include "real_frame_hook.h"
#include "windows_version.h"
#include "eam/ls_shaders.h"
#include "../host/host_impl.h"
#include "../addon/file_hash.h"
#include <wrl/client.h>
#include <atomic>
#include <mutex>
#include <vector>
#include <cstdio>
#pragma comment(lib, "version.lib")
using Microsoft::WRL::ComPtr;
namespace RealFrameHook {
namespace {
std::atomic<uint64_t> settings{0}, serial{0}, epochs{0};
std::atomic<EamLsRuntime> runtime{EamLsRuntime::Unknown};
eam::ScalingGate gate;
std::atomic<bool> runtimeChecked{false}, hookFailed{false};
std::atomic<uint64_t> dispatches{0}, captures{0}, lastDispatch{0}, lastCapture{0}, settingsAt{0};
std::mutex diagnosticMutex;
Diagnostics diagnostic;
std::atomic<EamFrameSupport> support{EamFrameSupport::Waiting};
struct State {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11Texture2D> transformed, candidate;
    ComPtr<ID3D11ShaderResourceView> transformedView, savedView;
    uint64_t settings = 0, epoch = 0, candidateSettings = 0;
    UINT width = 0, height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    bool replace = false;
};
thread_local State state;
void PauseUnsupported(eam::HostImpl* host, EamFrameSupport reason, const char* detail = "") {
    { std::lock_guard<std::mutex> lock(diagnosticMutex);diagnostic.captureError=detail; }
    if(*detail)host->Log(EAM_LOG_WARN,detail);
    support=reason;
    while(host->RealFrameRequired())Sleep(25);
}
ComPtr<ID3D11Texture2D> Texture(ID3D11View* view) {
    ComPtr<ID3D11Resource> resource;ComPtr<ID3D11Texture2D> texture;
    if(view){view->GetResource(&resource);resource.As(&texture);}return texture;
}
bool Transform(eam::HostImpl* host, ID3D11DeviceContext* ctx, ID3D11Texture2D* original, uint64_t config,
               ID3D11UnorderedAccessView* history = nullptr) {
    D3D11_TEXTURE2D_DESC d{};original->GetDesc(&d);
    { std::lock_guard<std::mutex> lock(diagnosticMutex); diagnostic.width=d.Width;diagnostic.height=d.Height;diagnostic.format=d.Format;diagnostic.captureError.clear(); }
    const bool hdr = ((config>>24)&1)!=0;
    const bool sdr = d.Format==DXGI_FORMAT_R8G8B8A8_UNORM && !hdr;
    const bool scrgb = d.Format==DXGI_FORMAT_R16G16B16A16_FLOAT && hdr;
    if((!sdr&&!scrgb)||d.SampleDesc.Count!=1||d.ArraySize!=1||!d.MipLevels||!d.Width||!d.Height) {
        char detail[200];snprintf(detail,sizeof detail,"Unsupported capture: %ux%u, format %u, HDR %d, samples %u, array %u, mips %u",d.Width,d.Height,unsigned(d.Format),hdr,d.SampleDesc.Count,d.ArraySize,d.MipLevels);
        PauseUnsupported(host,EamFrameSupport::UnsupportedTexture,detail);
        return false;
    }
    ComPtr<ID3D11Device> device;ctx->GetDevice(&device);
    if(state.device!=device||state.settings!=config||state.width!=d.Width||state.height!=d.Height||state.format!=d.Format) {
        ObserveDevice(device.Get());
        state.transformed.Reset();state.transformedView.Reset();state.device=device;
        state.settings=config;state.width=d.Width;state.height=d.Height;state.format=d.Format;state.epoch=++epochs;
    }
    if(!state.transformed) {
        d.Usage=D3D11_USAGE_DEFAULT;d.CPUAccessFlags=0;d.MiscFlags=0;d.MipLevels=1;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        HRESULT result=device->CreateTexture2D(&d,nullptr,&state.transformed);
        if(SUCCEEDED(result))result=device->CreateShaderResourceView(state.transformed.Get(),nullptr,&state.transformedView);
        if(FAILED(result)) {
            state.transformed.Reset();state.transformedView.Reset();
            char detail[160];snprintf(detail,sizeof detail,"Capture handoff allocation failed (0x%08X); reduce capture size/check VRAM",unsigned(result));
            PauseUnsupported(host,EamFrameSupport::UnsupportedTexture,detail);
            return false;
        }
    }
    EamRealFrame frame{};frame.context=ctx;frame.original=original;frame.output=state.transformed.Get();
    frame.width=d.Width;frame.height=d.Height;frame.encoding=sdr?EamFrameEncoding::Sdr709:EamFrameEncoding::ScRgb;
    frame.sequence=++serial;frame.epoch=state.epoch;
    support=EamFrameSupport::Ready;
    ++captures; lastCapture=GetTickCount64();
    return host->InvokeRealFrame(frame, history);
}
}
eam::ScalingGate& Gate() { return gate; }
void VerifyRuntime(HMODULE module) {
    wchar_t path[32768]{};
    runtime = module && GetModuleFileNameW(module,path,32768)
        ? EamIdentifyLs(eam::FileSHA256(path)) : EamLsRuntime::Unknown;
    // Check the same predicate used by both verified DLLs. Compatibility mode
    // can make LS choose DXGI even when the underlying Windows build is new.
    using BuildCheck = bool (__fastcall*)(unsigned);
    const auto check = runtime != EamLsRuntime::Unknown
        ? reinterpret_cast<BuildCheck>(GetProcAddress(module, "IsWindowsBuildAtLeast")) : nullptr;
    const auto build = eam::WindowsVersionInfo().dwBuildNumber;
    gate.Initialize(runtime, build, check && check(eam::kMinimumWgcBuild));
    DWORD ignored=0;
    const DWORD size=GetFileVersionInfoSizeW(path,&ignored);
    std::vector<unsigned char> bytes(size);
    VS_FIXEDFILEINFO* info=nullptr;UINT count=0;
    std::lock_guard<std::mutex> lock(diagnosticMutex);
    if(size&&GetFileVersionInfoW(path,0,size,bytes.data())&&VerQueryValueW(bytes.data(),L"\\",reinterpret_cast<void**>(&info),&count)&&count>=sizeof(*info)) {
        char version[64];snprintf(version,sizeof version,"%u.%u.%u.%u",HIWORD(info->dwFileVersionMS),LOWORD(info->dwFileVersionMS),HIWORD(info->dwFileVersionLS),LOWORD(info->dwFileVersionLS));
        diagnostic.runtimeVersion=version;
    }
    diagnostic.windowsBuild=build;
    runtimeChecked=true;
}
void SettingsChanging(){settings=0;settingsAt=GetTickCount64();support=EamFrameSupport::SettingsChanging;}
void SetSettings(int fg,int capture,int scaler,bool hdr) {
    const uint64_t generation=(++epochs)<<32;
    settings=generation|(uint64_t(fg&255))|(uint64_t(capture&255)<<8)|(uint64_t(scaler&255)<<16)|(uint64_t(hdr)<<24);
    dispatches=0;captures=0;lastDispatch=0;lastCapture=0;settingsAt=GetTickCount64();
    const auto profile=EamProfileSupport(runtime,true,fg,capture,scaler);
    support=profile==EamFrameSupport::Ready?EamFrameSupport::Waiting:profile;
    { std::lock_guard<std::mutex> lock(diagnosticMutex);diagnostic.captureError.clear();diagnostic.width=0;diagnostic.height=0;diagnostic.format=0; }
}
EamFrameSupport Support(){
    if (const auto state = gate.State(); eam::ScalingGate::Blocked(state)) return state;
    if(runtimeChecked && runtime==EamLsRuntime::Unknown)return EamFrameSupport::UnsupportedRuntime;
    if(hookFailed)return EamFrameSupport::HookUnavailable;
    return support.load();
}
void HookFailed(const char* reason) {
    { std::lock_guard<std::mutex> lock(diagnosticMutex); diagnostic.hookError=reason; }
    hookFailed=true;
}
void CallbackFailed(){support=EamFrameSupport::CallbackFailed;}
void ObserveDevice(ID3D11Device* device) {
    ComPtr<IDXGIDevice> dxgi;ComPtr<IDXGIAdapter> adapter;DXGI_ADAPTER_DESC desc{};
    if(!device||FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgi)))||FAILED(dxgi->GetAdapter(&adapter))||FAILED(adapter->GetDesc(&desc)))return;
    char name[512]{};WideCharToMultiByte(CP_UTF8,0,desc.Description,-1,name,sizeof name,nullptr,nullptr);
    LARGE_INTEGER version{};char driver[64]{};
    if(SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice),&version)))
        snprintf(driver,sizeof driver,"%u.%u.%u.%u",HIWORD(version.HighPart),LOWORD(version.HighPart),HIWORD(version.LowPart),LOWORD(version.LowPart));
    std::lock_guard<std::mutex> lock(diagnosticMutex);diagnostic.adapter=name;diagnostic.driver=driver;
    if(diagnostic.hookError.rfind("LS D3D11 device creation failed",0)==0){diagnostic.hookError.clear();hookFailed=false;}
}
Diagnostics GetDiagnostics() {
    std::lock_guard<std::mutex> lock(diagnosticMutex);auto d=diagnostic;
    const auto config=settings.load();d.configured=config!=0;d.fg=config&255;d.capture=(config>>8)&255;d.scaler=(config>>16)&255;d.hdr=((config>>24)&1)!=0;
    d.scaling=gate.State();
    d.runtimeChecked=runtimeChecked;d.runtime=runtime;d.dispatches=dispatches;d.captures=captures;
    d.lastDispatch=lastDispatch;d.lastCapture=lastCapture;d.settingsAt=settingsAt;return d;
}
void Before(eam::HostImpl* host,ID3D11DeviceContext* ctx,UINT x,UINT y,UINT z) {
    state.candidate.Reset();state.savedView.Reset();state.replace=false;
    // Dispatch observation is also used by standalone upscalers. Only the
    // transform itself depends on an NR callback being registered.
    ++dispatches;lastDispatch=GetTickCount64();
    if(!host->RealFrameActive())return;
    uint64_t config=0;
    for (;;) {
        config=settings.load();
        const unsigned fg=config&255,capture=(config>>8)&255,scaler=(config>>16)&255;
        const EamFrameSupport problem=EamProfileSupport(runtime,config!=0,fg,capture,scaler);
        if(problem==EamFrameSupport::Ready)break;
        support=problem;
        if(!host->RealFrameRequired())return;
        Sleep(25);
    }
    const auto fg=EamDecodeFg(runtime,config&255);
    const unsigned scaler=(config>>16)&255;
    ComPtr<ID3D11ComputeShader> cs;ctx->CSGetShader(&cs,nullptr,nullptr);eam::ShaderSha256 sha{};
    if(!eam::ReadShaderSha256(cs.Get(),sha)){
        PauseUnsupported(host,EamFrameSupport::UnrecognizedShader,"No bytecode identity on the LS compute shader; restart LS and check hook installation");
        return;
    }
    if(fg==EamLsFg::Lsfg3) {
        if(sha!=eam::ls::Lsfg3Capture)return;
        ComPtr<ID3D11UnorderedAccessView> output;ctx->CSGetUnorderedAccessViews(0,1,&output);
        auto t=Texture(output.Get());
        if(!t){PauseUnsupported(host,EamFrameSupport::UnsupportedTexture,"LS capture output texture is missing");return;}
        D3D11_TEXTURE2D_DESC d{};t->GetDesc(&d);
        if(x!=(d.Width+7)/8||y!=(d.Height+7)/8||z!=1||d.MiscFlags!=0){PauseUnsupported(host,EamFrameSupport::UnsupportedTexture,"LS capture dispatch/texture shape differs from the supported path");return;}
        state.candidate=t;state.candidateSettings=config; // before any luminance/flow/history consumer
        return;
    }

    // LSFG 4 reads the capture once for both colour history and motion analysis.
    // Substitute t0 before that dispatch, never at the later per-present scaler.
    if(fg==EamLsFg::Lsfg4) {
        if(sha!=eam::ls::Lsfg4Capture)return;
    } else if(scaler==0 ? sha!=eam::ls::Copy : (sha!=eam::ls::Nis && sha!=eam::ls::NisHdr)) {
        return;
    }
    ctx->CSGetShaderResources(0,1,&state.savedView);
    auto t=Texture(state.savedView.Get());
    if(!t){PauseUnsupported(host,EamFrameSupport::UnsupportedTexture,"LS capture input texture is missing");return;}
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};state.savedView->GetDesc(&view);
    if(view.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D || view.Texture2D.MostDetailedMip!=0) {
        PauseUnsupported(host,EamFrameSupport::UnsupportedTexture,"LS capture input is not a mip-zero 2D texture");
        return;
    }
    if(fg==EamLsFg::Lsfg4) {
        // WGC can deliver one more old-size input after a resize. Dispatch
        // dimensions follow u0, while the transform must still use t0's size.
        ComPtr<ID3D11UnorderedAccessView> output;ctx->CSGetUnorderedAccessViews(0,1,&output);
        auto history=Texture(output.Get());
        D3D11_TEXTURE2D_DESC d{};if(history)history->GetDesc(&d);
        if(!history || x!=(d.Width+63)/64 || y!=(d.Height+63)/64 || z!=1) {
            PauseUnsupported(host,EamFrameSupport::UnsupportedTexture,"LSFG 4 capture dispatch differs from the supported path");
            return;
        }
    }
    if(Transform(host,ctx,t.Get(),config)) {
        ID3D11ShaderResourceView* v=state.transformedView.Get();ctx->CSSetShaderResources(0,1,&v);state.replace=true;
    }
}
void After(eam::HostImpl* host,ID3D11DeviceContext* ctx,UINT,UINT,UINT,bool executed) {
    if(state.replace) { ID3D11ShaderResourceView* v=state.savedView.Get();ctx->CSSetShaderResources(0,1,&v);state.replace=false; }
    state.savedView.Reset();
    if(!executed||!state.candidate)return;
    // Finish the exact capture identified by Before even if settings changed during
    // the dispatch. The next capture will enter a new epoch; this one still needs NR.
    const uint64_t config=state.candidateSettings;
    ComPtr<ID3D11UnorderedAccessView> uav;ctx->CSGetUnorderedAccessViews(0,1,&uav);
    ID3D11UnorderedAccessView* empty=nullptr;ctx->CSSetUnorderedAccessViews(0,1,&empty,nullptr);
    // Only the private capture history is writable. The original WGC input
    // to this pass must never be offered as a destination.
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc{};
    if (uav) uav->GetDesc(&desc);
    const bool writable = desc.ViewDimension == D3D11_UAV_DIMENSION_TEXTURE2D && !desc.Texture2D.MipSlice &&
                          Texture(uav.Get()) == state.candidate;
    if (Transform(host, ctx, state.candidate.Get(), config, writable ? uav.Get() : nullptr))
        ctx->CopySubresourceRegion(state.candidate.Get(), 0, 0, 0, 0, state.transformed.Get(), 0, nullptr);
    auto* restore=uav.Get();ctx->CSSetUnorderedAccessViews(0,1,&restore,nullptr);state.candidate.Reset();
}
void Shutdown(){SettingsChanging();}
}
