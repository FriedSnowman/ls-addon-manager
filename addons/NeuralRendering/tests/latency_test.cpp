// SPDX-License-Identifier: GPL-3.0-only
// Isolated request-to-completion latency including the D3D11 boundaries.
// Drain each frame, so previous GPU work cannot hide in the next sample.
#include "pipeline.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <random>

using namespace neural;

int wmain(int argc, wchar_t **argv) {
    if (argc < 2 || argc > 4) {
        puts("neural_latencytest <model> [scalePercent=70] [lsfg=4]");
        return 2;
    }
    PipelineSettings s;
    s.scalePercent = argc > 2 ? _wtoi(argv[2]) : 70;
    const int fg = argc > 3 ? _wtoi(argv[3]) : 4;
    if (s.scalePercent < 25 || s.scalePercent > 100 || (fg != 3 && fg != 4))
        return 2;
    constexpr unsigned w = 3840, h = 1800, warmup = 24, samples = 120;
    auto pipeline = std::make_unique<Pipeline>();
    try {
        wchar_t exe[32768]{};
        GetModuleFileNameW(nullptr, exe, 32768);
        const auto dir = std::filesystem::path(exe).parent_path();
        s.modelPath = std::filesystem::absolute(argv[1]).wstring();
        s.forwarderPath = (dir / L"NeuralRendering_nvngx.dll").wstring();
        s.cachePath = (dir / L"latency-test-cache").wstring();
        s.model.preset = 2;
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> ctx;
        Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                D3D11_SDK_VERSION, &device, nullptr, &ctx), "Capture device");
        ComPtr<IDXGIDevice> dxgi;
        Check(device.As(&dxgi), "Capture DXGI device");
        Check(dxgi->SetGPUThreadPriority(7), "Capture priority");
        ComPtr<ID3D11Device5> d5;
        ComPtr<ID3D11DeviceContext4> c4;
        ComPtr<ID3D11Fence> done;
        Check(device.As(&d5), "Fence device");
        Check(ctx.As(&c4), "Fence context");
        Check(d5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&done)), "Completion fence");

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w; desc.Height = h;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        ComPtr<ID3D11Texture2D> inputs[2], output, history;
        std::mt19937 rng(123);
        std::vector<unsigned> pixels(w * h);
        for (auto &v : pixels) v = rng() | 0xff000000;
        for (auto &input : inputs) {
            D3D11_SUBRESOURCE_DATA init{pixels.data(), w * 4, 0};
            Check(device->CreateTexture2D(&desc, &init, &input), "Translated capture");
            std::rotate(pixels.begin(), pixels.begin() + 8, pixels.end());
        }
        Check(device->CreateTexture2D(&desc, nullptr, &output), "Output");
        Check(device->CreateTexture2D(&desc, nullptr, &history), "History");
        ComPtr<ID3D11UnorderedAccessView> historyView;
        Check(device->CreateUnorderedAccessView(history.Get(), nullptr, &historyView), "History view");
        pipeline->Initialize(device.Get(), w, h, Encoding::Sdr709, s);
        EamRealFrame frame;
        frame.context = ctx.Get(); frame.output = output.Get();
        frame.width = w; frame.height = h;
        using Clock = std::chrono::steady_clock;
        auto ms = [](Clock::time_point start) {
            return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        };
        std::vector<double> total, cpu, prep, flow, model, summary;
        for (unsigned i = 0; i < warmup + samples; ++i) {
            frame.sequence = i + 1;
            auto *src = inputs[i % 2].Get();
            if (fg == 3) {
                ctx->CopyResource(history.Get(), src); // stand in for LS's capture dispatch
                Check(c4->Signal(done.Get(), 2 * i + 1), "Capture ready");
                ctx->Flush();
                Check(done->SetEventOnCompletion(2 * i + 1, nullptr), "Wait for capture");
                src = history.Get();
            }
            frame.original = src;
            const auto start = Clock::now();
            EamFrameWrite write{fg == 3 ? historyView.Get() : nullptr};
            pipeline->Process(frame, s.composition, {}, &write);
            if (write.destination != (fg == 3 ? EamFrameDestination::History : EamFrameDestination::Output))
                throw std::runtime_error("Unexpected handoff destination");
            const double submit = ms(start);
            Check(c4->Signal(done.Get(), 2 * i + 2), "History ready");
            ctx->Flush();
            Check(done->SetEventOnCompletion(2 * i + 2, nullptr), "Wait for output");
            const double elapsed = ms(start);
            if (i < warmup) continue;
            auto m = pipeline->Metrics();
            total.push_back(elapsed); cpu.push_back(submit); prep.push_back(m.prepareMs);
            flow.push_back(m.flowMs); model.push_back(m.modelMs); summary.push_back(m.summaryWaitMs);
        }
        auto m = pipeline->Metrics();
        if (!pipeline->Retire()) throw std::runtime_error("Retirement failed");
        printf("SDR %ux%u %u%% FG%d n=%u resets=%llu, median/p95 ms", w, h, s.scalePercent, fg, samples, m.resets);
        auto show = [](const char *name, std::vector<double> &values) {
            std::sort(values.begin(), values.end());
            printf(" %s=%.3f/%.3f", name, values[values.size()/2], values[values.size()*95/100]);
        };
        show("ready", total); show("submit", cpu); show("prepare", prep);
        show("flow", flow); show("model", model); show("summary", summary);
        puts("");
        return m.accepted == warmup + samples && m.resets == 1 ? 0 : 1;
    } catch (const std::exception &e) {
        fprintf(stderr, "Latency test failed: %s\n", e.what());
        if (!pipeline->Retire()) pipeline.release();
        return 1;
    }
}
