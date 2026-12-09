











    static void PublishPresentQueue(ID3D12CommandQueue* q, bool authoritative)
    {
        if (!q || !g_queueLockReady) return;
        EnterCriticalSection(&g_queueLock);
        if (authoritative || !g_presentQueuePinned)
        {
            if (q != g_presentQueue)
            {
                q->AddRef();
                if (g_presentQueue) g_presentQueue->Release();
                g_presentQueue = q;
            }
            if (authoritative && !g_presentQueuePinned)
            {
                g_presentQueuePinned = true;
                LOG("Present queue pinned from swapchain creation - owns the back buffers.");
            }
        }
        LeaveCriticalSection(&g_queueLock);
    }

    static void WINAPI hkExecuteCommandLists(
        ID3D12CommandQueue* queue, UINT numLists, ID3D12CommandList* const* lists)
    {



        if (!g_presentQueuePinned && g_queueLockReady && g_device && queue &&
            queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT)
        {
            EnterCriticalSection(&g_queueLock);
            if (queue != g_presentQueue)
            {
                ID3D12Device* d = nullptr;
                if (SUCCEEDED(queue->GetDevice(IID_PPV_ARGS(&d))))
                {
                    if (d == g_device)
                    {


                        queue->AddRef();
                        if (g_presentQueue)
                            g_presentQueue->Release();
                        g_presentQueue = queue;

                        static bool s_logged = false;
                        if (!s_logged)
                        {
                            s_logged = true;
                            LOG("Present queue captured (heuristic - creation queue not yet seen).");
                        }
                    }
                    d->Release();
                }
            }
            LeaveCriticalSection(&g_queueLock);
        }

        oExecuteCommandLists(queue, numLists, lists);
    }


    struct FrameStats
    {
        std::atomic<unsigned> presents{0}, notGameWindow{0}, notGameFacing{0}, busy{0},
            closed{0}, drawn{0}, notDrawn{0}, chainSwitches{0}, threadSwitches{0}, gpuWaits{0};
    };
    static FrameStats g_frameStats;



    static bool DrawOverlay(IDXGISwapChain3* swapChain)
    {



        if (!ReconcileSwapChain(swapChain) || !g_offscreenTex || !g_rtvHeap)
            return false;

        if (!EnsureCompositePipeline(g_scFormat))
            return false;





        ID3D12CommandQueue* submitQueue = nullptr;
        EnterCriticalSection(&g_queueLock);
        if (g_presentQueue)
        {
            submitQueue = g_presentQueue;
            submitQueue->AddRef();
        }
        LeaveCriticalSection(&g_queueLock);
        if (!submitQueue)
            return false;







        gui::SetDisplayHeight(static_cast<float>(g_scHeight));
        if (gui::FontsNeedRebuild())
        {
            WaitForOverlayIdle();
            ImGui_ImplDX12_InvalidateDeviceObjects();
            gui::RebuildFonts();
        }



        State::Get().renderTid = GetCurrentThreadId();

        ImGui_ImplDX12_NewFrame();
        ImGui_ImplWin32_NewFrame();












        if (g_scWidth && g_scHeight)
        {
            ImGuiIO& io = ImGui::GetIO();
            const float tw = static_cast<float>(g_scWidth), th = static_cast<float>(g_scHeight);
            if (io.DisplaySize.x != tw || io.DisplaySize.y != th)
            {
                static UINT s_saidW = 0, s_saidH = 0;
                if (s_saidW != g_scWidth || s_saidH != g_scHeight)
                {
                    s_saidW = g_scWidth; s_saidH = g_scHeight;
                    LOG("[overlay] the window is %.0fx%.0f and the target this mod draws into is %ux%u, so the menu is built at the target's size and stretched with the rest of the frame.",
                        io.DisplaySize.x, io.DisplaySize.y, g_scWidth, g_scHeight);
                }
                io.DisplaySize = ImVec2(tw, th);
            }
            input::SetOverlaySize(tw, th);
        }
        gui::FeedInput();
        ImGui::NewFrame();

        gui::Render();

        ImGui::Render();

        const UINT idx = swapChain->GetCurrentBackBufferIndex();
        if (idx >= g_frames.size() || !g_frames[idx].renderTarget)
        {



            submitQueue->Release();
            return false;
        }
        FrameContext& frame = g_frames[idx];








        auto completed = g_fence->GetCompletedValue();
        if (completed != UINT64_MAX && completed < frame.fenceValue &&
            SUCCEEDED(g_fence->SetEventOnCompletion(frame.fenceValue, g_frameFenceEvent)))
        {
            g_frameStats.gpuWaits.fetch_add(1, std::memory_order_relaxed);
            WaitForSingleObject(g_frameFenceEvent, 100);
            completed = g_fence->GetCompletedValue();
        }
        if (completed < frame.fenceValue || completed == UINT64_MAX ||
            FAILED(frame.commandAllocator->Reset()) ||
            FAILED(g_commandList->Reset(frame.commandAllocator, nullptr)))
        {
            submitQueue->Release();
            return false;
        }


        D3D12_RESOURCE_BARRIER offscreenBarrier = {};
        offscreenBarrier.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        offscreenBarrier.Flags                  = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        offscreenBarrier.Transition.pResource   = g_offscreenTex;
        offscreenBarrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        offscreenBarrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        offscreenBarrier.Transition.StateAfter  = D3D12_RESOURCE_STATE_RENDER_TARGET;
        g_commandList->ResourceBarrier(1, &offscreenBarrier);

        const float transparent[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        g_commandList->OMSetRenderTargets(1, &g_offscreenRtv, FALSE, nullptr);
        g_commandList->ClearRenderTargetView(g_offscreenRtv, transparent, 0, nullptr);
        g_commandList->SetDescriptorHeaps(1, &g_srvHeap);


        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), g_commandList);

        offscreenBarrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        offscreenBarrier.Transition.StateAfter  = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        g_commandList->ResourceBarrier(1, &offscreenBarrier);



        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Flags                  = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        barrier.Transition.pResource   = frame.renderTarget;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;

        const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(g_scWidth), static_cast<float>(g_scHeight), 0.0f, 1.0f };
        const D3D12_RECT     scissor  = { 0, 0, static_cast<LONG>(g_scWidth), static_cast<LONG>(g_scHeight) };

        // The screen effects: the game's frame is copied and drawn back over
        // itself - blurred, its colours pulled apart, graded, faded - before
        // the overlay goes on top, so F.A.P.S's windows stay as they are.
        const float aspect = g_scHeight ? static_cast<float>(g_scWidth) / static_cast<float>(g_scHeight) : 1.0f;
        const auto screen = gui::CurrentScreen(aspect);
        const bool aberrate = screen.on && EnsureFrameCopy(frame.renderTarget) && EnsureAberrationPipeline(g_scFormat);
        if (aberrate)
        {
            D3D12_RESOURCE_BARRIER copyBarriers[2] = {};
            copyBarriers[0] = barrier;
            copyBarriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
            copyBarriers[0].Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_SOURCE;
            copyBarriers[1].Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            copyBarriers[1].Transition.pResource   = g_frameCopy;
            copyBarriers[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            copyBarriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            copyBarriers[1].Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_DEST;
            g_commandList->ResourceBarrier(2, copyBarriers);
            g_commandList->CopyResource(g_frameCopy, frame.renderTarget);
            copyBarriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
            copyBarriers[0].Transition.StateAfter  = D3D12_RESOURCE_STATE_RENDER_TARGET;
            copyBarriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            copyBarriers[1].Transition.StateAfter  = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            g_commandList->ResourceBarrier(2, copyBarriers);

            g_commandList->OMSetRenderTargets(1, &frame.rtvHandle, FALSE, nullptr);
            g_commandList->RSSetViewports(1, &viewport);
            g_commandList->RSSetScissorRects(1, &scissor);
            g_commandList->SetGraphicsRootSignature(g_aberrationRootSig);
            g_commandList->SetPipelineState(g_aberrationPSO);
            g_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            // Aberration and blur, then the grade in linear light (aberration.hlsl's Params).
            const float constants[kScreenConstants] = {
                screen.aberration * kAberrationMax, static_cast<float>(CompositeModeForColorSpace(g_colorSpace)),
                kPaperWhiteNits, screen.saturation,
                screen.gain[0], screen.gain[1], screen.gain[2], screen.exposure,
                screen.contrast, screen.hue, screen.vignette, screen.bars,
                screen.fade[0], screen.fade[1], screen.fade[2], screen.fade[3],
                screen.tint[0], screen.tint[1], screen.tint[2], screen.tint[3],
                screen.blur, screen.focusBlur, screen.focus[0], screen.focus[1],
                screen.focusRadius, screen.focusFeather, aspect, screen.grading ? 1.0f : 0.0f };
            g_commandList->SetGraphicsRoot32BitConstants(0, kScreenConstants, constants, 0);
            D3D12_GPU_DESCRIPTOR_HANDLE copySrv = g_srvHeap->GetGPUDescriptorHandleForHeapStart();
            copySrv.ptr += static_cast<UINT64>(kFrameCopySrvSlot) *
                g_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            g_commandList->SetGraphicsRootDescriptorTable(1, copySrv);
            g_commandList->DrawInstanced(3, 1, 0, 0);
        }
        else
        {
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
            barrier.Transition.StateAfter  = D3D12_RESOURCE_STATE_RENDER_TARGET;
            g_commandList->ResourceBarrier(1, &barrier);
        }
        g_commandList->OMSetRenderTargets(1, &frame.rtvHandle, FALSE, nullptr);
        g_commandList->RSSetViewports(1, &viewport);
        g_commandList->RSSetScissorRects(1, &scissor);

        g_commandList->SetGraphicsRootSignature(g_compositeRootSig);
        g_commandList->SetPipelineState(g_compositePSO);
        g_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        const struct { UINT mode; float paperWhiteNits; float pad[2]; } params =
            { CompositeModeForColorSpace(g_colorSpace), kPaperWhiteNits, { 0.0f, 0.0f } };
        g_commandList->SetGraphicsRoot32BitConstants(0, 4, &params, 0);

        D3D12_GPU_DESCRIPTOR_HANDLE offscreenSrvGpu = g_srvHeap->GetGPUDescriptorHandleForHeapStart();
        offscreenSrvGpu.ptr += static_cast<UINT64>(kOffscreenSrvSlot) *
            g_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        g_commandList->SetGraphicsRootDescriptorTable(1, offscreenSrvGpu);

        g_commandList->DrawInstanced(3, 1, 0, 0);

        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        barrier.Transition.StateAfter  = D3D12_RESOURCE_STATE_PRESENT;
        g_commandList->ResourceBarrier(1, &barrier);

        if (FAILED(g_commandList->Close()))
        {
            submitQueue->Release();
            return false;
        }

        ID3D12CommandList* toExec[] = { g_commandList };
        submitQueue->ExecuteCommandLists(1, toExec);
        const auto signal = submitQueue->Signal(g_fence, g_fenceValue + 1);
        submitQueue->Release();
        if (FAILED(signal))
        {

            LOG_ERR("Overlay fence signal failed (0x%08X) - overlay disabled.", signal);
            g_renderDisabled = true;
            return false;
        }
        frame.fenceValue = ++g_fenceValue;
        return true;
    }













    static void CountNotGameWindow() { g_frameStats.notGameWindow.fetch_add(1, std::memory_order_relaxed); }

    // The frame-generation libraries loaded now, and which frame generation they make up when that can be told: the
    // game loads Streamline's interposer whatever the card, and may load more than one maker's frame generation (AMD's
    // and Intel's side by side, say), with its own settings choosing which runs.
    struct FrameGenerationLoaded
    {
        std::string libraries;  // "a.dll, b.dll"; empty for none
        std::string kind;       // "AMD FSR frame generation" when one maker's alone is loaded; empty otherwise
    };
    static FrameGenerationLoaded FrameGenerationNow()
    {
        static const char* const kModules[] = {
            "sl.interposer.dll", "sl.dlss_g.dll", "nvngx_dlssg.dll",
            "amd_fidelityfx_loader_dx12.dll", "amd_fidelityfx_framegeneration_dx12.dll",
            "libxess_fg.dll" };
        FrameGenerationLoaded now;
        for (const char* m : kModules)
            if (GetModuleHandleA(m))
                now.libraries += (now.libraries.empty() ? "" : ", ") + std::string(m);
        const bool dlss = GetModuleHandleA("sl.dlss_g.dll") || GetModuleHandleA("nvngx_dlssg.dll");
        const bool fsr = GetModuleHandleA("amd_fidelityfx_framegeneration_dx12.dll") != nullptr;
        const bool xess = GetModuleHandleA("libxess_fg.dll") != nullptr;
        if (int(dlss) + int(fsr) + int(xess) == 1)
            now.kind = dlss ? "DLSS frame generation" : fsr ? "AMD FSR frame generation" : "Intel XeSS frame generation";
        return now;
    }
    // "frame-generation libraries are loaded (a.dll, b.dll)" or "AMD FSR frame generation is loaded (...)", for log lines.
    static std::string FrameGenerationText()
    {
        const auto now = FrameGenerationNow();
        if (now.libraries.empty())
            return "no frame-generation library is loaded";
        return (now.kind.empty() ? std::string("frame-generation libraries are") : now.kind + " is") + " loaded (" + now.libraries + ")";
    }

    static void LogFrameGenerationModules()
    {
        const auto now = FrameGenerationNow();
        static std::string s_last = "?";
        if (now.libraries == s_last)
            return;
        s_last = now.libraries;
        if (now.libraries.empty())
            LOG("[frames] frame generation libraries loaded: none.");
        else if (!now.kind.empty())
            LOG("[frames] frame generation libraries loaded: %s (%s).", now.libraries.c_str(), now.kind.c_str());
        else
            LOG("[frames] frame generation libraries loaded: %s (the game's own settings choose which, if any, runs).",
                now.libraries.c_str());
    }


    static void FrameReport(bool open)
    {
        static bool s_wasOpen = false;
        static DWORD s_until = 0, s_last = 0;
        static unsigned s_lines = 0;
        const DWORD now = GetTickCount();
        auto& f = g_frameStats;
        const auto take = [](std::atomic<unsigned>& n) { return n.exchange(0, std::memory_order_relaxed); };
        if (open && !s_wasOpen)
        {
            LogFrameGenerationModules();
            if (!s_until)
            {


                for (auto* n : { &f.presents, &f.notGameWindow, &f.notGameFacing, &f.busy, &f.closed,
                                 &f.drawn, &f.notDrawn, &f.chainSwitches, &f.threadSwitches, &f.gpuWaits })
                    take(*n);
                s_last = now;
            }
            s_until = now + 20000;
        }
        s_wasOpen = open;
        // Kliffhanger opens the overlay for every conversation, so the
        // per-second report is opt-in ([Overlay] ReportFrames=1).
        if (!Settings::Get().reportFrames)
            return;
        if (!s_until || static_cast<LONG>(now - s_last) < 1000)
            return;
        const unsigned presents = take(f.presents), notGameWindow = take(f.notGameWindow),
                       notGameFacing = take(f.notGameFacing), busy = take(f.busy),
                       closed = take(f.closed), drawn = take(f.drawn), notDrawn = take(f.notDrawn),
                       chains = take(f.chainSwitches), threads = take(f.threadSwitches),
                       waits = take(f.gpuWaits);
        if (s_lines < 120)
        {
            ++s_lines;
            LOG("[frames] %.1f s: %u presents; menu drawn on %u, draw failed on %u, menu closed on %u, "
                "skipped: %u another window, %u not the game's frames, %u still drawing the last one; "
                "%u swapchain switches, %u thread switches; waited for the GPU on %u.%s",
                (now - s_last) / 1000.0, presents, drawn, notDrawn, closed, notGameWindow, notGameFacing, busy,
                chains, threads, waits, s_lines == 120 ? " No more of these lines this session." : "");
        }
        s_last = now;
        if (static_cast<LONG>(now - s_until) >= 0)
            s_until = 0;
    }





    static bool RenderOverlayFrame(IDXGISwapChain3* swapChain, bool isGameFacing, UINT flags,
                              ID3D12CommandQueue* presentQueue = nullptr)
    {



        g_presentSeen.fetch_add(1, std::memory_order_relaxed);



        auto& f = g_frameStats;
        f.presents.fetch_add(1, std::memory_order_relaxed);
        static IDXGISwapChain3* s_chain = nullptr;
        static DWORD s_thread = 0;
        const DWORD thread = GetCurrentThreadId();
        if (s_chain && s_chain != swapChain)
            f.chainSwitches.fetch_add(1, std::memory_order_relaxed);
        if (s_thread && s_thread != thread)
            f.threadSwitches.fetch_add(1, std::memory_order_relaxed);
        s_chain = swapChain;
        s_thread = thread;

        if (!isGameFacing || (flags & DXGI_PRESENT_TEST))
        {
            g_frameStats.notGameFacing.fetch_add(1, std::memory_order_relaxed);
            FrameReport(gui::WantsDraw());
            return false;
        }

        if (g_initFailed || g_renderDisabled)
            return false;




        gui::PollToggle();
        const bool open = gui::WantsDraw();
        FrameReport(open);
        if (!open)
        {
            g_frameStats.closed.fetch_add(1, std::memory_order_relaxed);
            if (g_imguiReady)
                gui::FeedInput();
            return false;
        }

        bool drew = false;
        __try
        {
            if (!g_imguiReady)
            {
                DXGI_SWAP_CHAIN_DESC desc = {};
                if (FAILED(swapChain->GetDesc(&desc)) || !desc.OutputWindow ||
                    !desc.BufferCount ||
                    GetAncestor(desc.OutputWindow, GA_ROOT) != GetForegroundWindow())
                    return false;

                LOG("[overlay] Menu requested; initialising the renderer.");
                if (!InitImGui(swapChain))
                {
                    g_initFailed = true;
                    State::Get().menuOpen = false;
                    CleanupRenderTargets();
                    ReleaseOffscreenTarget();
                    LOG_ERR("ModActivator overlay initialization failed.");
                    return false;
                }
                g_imguiReady = true;
            }

            if (presentQueue)
                PublishPresentQueue(presentQueue, true);

            hooks::EnsureXInputHooks();
            drew = DrawOverlay(swapChain);
            (drew ? g_frameStats.drawn : g_frameStats.notDrawn).fetch_add(1, std::memory_order_relaxed);



            if (drew)
                State::Get().lastDrawAt = GetTickCount();
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            LOG_ERR("Overlay crashed (exception 0x%08X) - overlay disabled, game continues.",
                    GetExceptionCode());
            g_renderDisabled = true;
            State::Get().menuOpen = false;
        }
        return drew;
    }

    static bool RenderOverlay(IDXGISwapChain3* swapChain, bool isGameFacing, UINT flags,
                              ID3D12CommandQueue* presentQueue = nullptr)
    {


        static std::atomic_flag busy = ATOMIC_FLAG_INIT;
        if (busy.test_and_set(std::memory_order_acquire))
        {
            g_frameStats.busy.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        struct UnlockOnReturn
        {
            std::atomic_flag& flag;
            ~UnlockOnReturn() { flag.clear(std::memory_order_release); }
        } unlock{busy};
        return RenderOverlayFrame(swapChain, isGameFacing, flags, presentQueue);
    }
