#include "PCH.h"
#include "logistics/InvSnapshot.h"   // INVARIANTS #84: inventory reads through the main-built snapshot
#include "apmf/APMFBridge.h"   // InCombat: a Harbinger combat substrate is not combat (ABI v26)
#include "Runtime.h"   // SeatVerified(): the mit-3.7 F1 self-check gate

// d3d11.h drags in windows.h, which CommonLibSSE-NG never includes.
// WIN32_LEAN_AND_MEAN / NOMINMAX come from CMakePresets; the GetObject macro
// does not, and wingdi.h #defines GetObject -> GetObjectW, which silently
// hijacks BGSDefaultObjectManager::GetObject<T>(). #undef AFTER the includes
// (ENGINE_NOTES §9 -- a compile error that reads like nonsense).
#include <d3d11.h>
#include <dxgi.h>
#include <cmath>
#include <cctype>
#include <cstring>
#include <unordered_set>
#include <filesystem>
#undef GetObject

#include <imgui.h>
#include <imgui_internal.h>   // nav state (NavWindow/NavLayer/NavId) for the cascaded B back-out
#include <imgui_impl_dx11.h>
// VENDORED (native/imgui_impl_win32.h, upstream v1.92.8), not vcpkg: the TU is
// compiled into this target with IMGUI_IMPL_WIN32_DISABLE_GAMEPAD so the
// backend's XInput poll cannot race the input hook's gamepad feed (v1.0.59).
#include "imgui_impl_win32.h"

#include "Board.h"
#include "Board_internal.h"   // shared Board-family substrate (mechanical split)
#include "Progression.h"   // #74: the frozen catalog — lock-free render reads by contract
#include "Followers.h"
#include "Rapport.h"
#include "Config.h"
#include "cast/Actuation.h"   // CastRoadUnsupported: the spell picker hides spells MFO cannot cast animated
#include "logistics/Logistics.h"
#include "logistics/Errand.h"   // R3: Errand::Describe for the follower row   // IsLooting/IsTrading for the [C][L][T] activity glyphs
#include "Forms.h"
#include "State.h"
#include "Probe.h"
#include "ProgProbe.h"
#include "progression/ProgAllocator.h"
#include "MainThread.h"
#include "EngineOps.h"   // INVARIANTS #83: LiveCountOnMain (the teach is re-checked on the main thread)
#include "Vocabulary.h"
#include "Taunt.h"   // MeleeInRightHand: act.taunt is offered only with a melee weapon in the right hand
#include "Scheduler.h"
#include "iaus/SpellBook.h"   // batch I item 7: WouldWeigh filters the Classes tab's Teach Spells page
#include "Diagnostics.h"  // SEV-1: PumpTickGate/CurrentPumpEpoch to drain the focus-fire sink

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace MFO::Board {

    namespace {

        // ── shared state ────────────────────────────────────────────────────
        // Two mutexes, NEVER nested, per ARCHITECTURE.md §3.1.
        std::mutex g_snapMx;      // guards g_snapshot
        Snapshot   g_snapshot;

        std::atomic<bool> g_ready{ false };   // D3D init succeeded
        // OFF until a game is actually loaded. g_ready goes true at renderer init,
        // long before any save, so defaulting this on drew the HUD over the
        // title screen, loading screens and every vanilla menu.
        std::atomic<bool> g_hud{ false };      // compact readout -- passive, never takes input
        std::atomic<bool> g_cursorInit{ false };
        std::atomic<float> g_cursorX{ 0.0f }, g_cursorY{ 0.0f };
        std::atomic<std::uint64_t> g_frame{ 0 };
        // CLOSE GRACE: a steady_clock DEADLINE (ns since the steady epoch, 0 =
        // inactive) up to which the input hook keeps swallowing after a board
        // close, so the button PRESS that closed the board doesn't leak its
        // release (or a held edge) to the game and pop the Tween menu. Ends early
        // on the first release; this is only the safety cap. Set by CloseBoard().
        // NOTE: keyed to WALL time, not g_frame — g_frame ticks only in
        // PublishSnapshot (~532ms while the board is CLOSED), so the old
        // "g_frame + 30" cap was ~16s, not ~0.5s: a missed release could swallow
        // real input for up to 16s.
        std::atomic<std::int64_t> g_closeGrace{ 0 };
        constexpr std::chrono::milliseconds kCloseGraceMs{ 500 };   // ~30 frames @60fps

        // io.DisplaySize LIES under Proton/upscalers: the Win32 backend reads
        // GetClientRect, which can disagree with the backbuffer. Cache the real
        // size and overwrite every frame (ENGINE_NOTES §9).
        float g_bbW = 0.0f, g_bbH = 0.0f;

        // Baked typefaces (MEO parity). body is added first so it is the DEFAULT
        // font -- all board text uses it; head is pushed for the drawn title.
        // Null -> the TTF was missing and ImGui's default bitmap font is used
        // (with the FontGlobalScale fallback).
        ImFont* g_fontBody = nullptr;

        ID3D11Device*        g_device  = nullptr;
        ID3D11DeviceContext* g_context = nullptr;

        // ── overlay health probe (marth validates the whole pipeline via one
        // grep of MFO.log over SSH; see the [overlay-probe] lines) ────────────
        std::atomic<std::uint64_t> g_probePresent{ 0 };   // rendered Present frames
        std::atomic<std::uint64_t> g_probeResize { 0 };   // ResizeBuffers fired
        std::atomic<std::uint64_t> g_probeKbd{ 0 }, g_probeMouse{ 0 }, g_probePad{ 0 };
        std::atomic<bool> g_hooksInstalled{ false };  // Present/Resize vtable hooks in
        std::atomic<bool> g_wndProcSwapped{ false };  // WndProc swap done (old proc captured)
        std::atomic<bool> g_controlsBlocked{ false }; // ControlMap consume edge (board open)

        // TRUE once InstallInputHook() has actually written the InputDispatch
        // call-site trampoline (1.6.1170 and 1.5.97 -- see that function, which
        // gates each runtime on its OWN disassembly). It selects between the
        // project's TWO input paths, which are mutually exclusive:
        //
        //   trampoline path (1.6.1170, 1.5.97): the trampoline reads the events for the
        //     board AND nulls the caller's head pointer, so nothing reaches the
        //     engine's own sinks at all. THE TRAMPOLINE FEEDS THE BOARD. The
        //     InputSink is NOT registered (it would see an empty list anyway --
        //     the null happens BEFORE the dispatch it rides on) and
        //     SyncControlBlock is a no-op, because two consumers fighting over
        //     one input stream is exactly how v2.0.0-2.0.3 got into trouble.
        //
        //   sink path (every other runtime): unchanged from v2.0.3. THE
        //     InputSink FEEDS THE BOARD and SyncControlBlock consumes via the
        //     engine's ToggleControls. A sink cannot null the array, so this
        //     path still cannot stop input the control flags do not cover
        //     (Favorites on d-pad up is the known hole) -- 1.7.x keeps the
        //     v2.0.3 behaviour it has today until its offsets are verified.
        //
        // Written once at plugin load, read from the render + input threads.
        std::atomic<bool> g_inputTrampoline{ false };

        bool g_stickNav[4] = { false, false, false, false };   // up/down/left/right
        std::atomic<bool> g_boardKeyDownSeen{ false };   // iBoardKey close-on-release, mirrors g_shoutDownSeen
        std::atomic<bool> g_shoutDownSeen{ false };

        // ── input translation ───────────────────────────────────────────────
        ImGuiKey GamepadToImGuiKey(std::uint32_t a_key) {
            using K = RE::BSWin32GamepadDevice::Key;
            switch (static_cast<K>(a_key)) {
            case K::kUp:            return ImGuiKey_GamepadDpadUp;
            case K::kDown:          return ImGuiKey_GamepadDpadDown;
            case K::kLeft:          return ImGuiKey_GamepadDpadLeft;
            case K::kRight:         return ImGuiKey_GamepadDpadRight;
            case K::kA:             return ImGuiKey_GamepadFaceDown;
            case K::kX:             return ImGuiKey_GamepadFaceLeft;
            case K::kY:             return ImGuiKey_GamepadFaceUp;
            case K::kLeftShoulder:  return ImGuiKey_GamepadL1;
            case K::kRightShoulder: return ImGuiKey_GamepadR1;
            // View/Back cycles the panels (Followers <-> Gambits). ImGui nav
            // never binds GamepadBack, so it is a free command button.
            case K::kBack:          return ImGuiKey_GamepadBack;
            default:                return ImGuiKey_None;
            }
            // kB is deliberately ABSENT here: the hook forwards it through an
            // explicit branch (see InputDispatchHook) that documents B's
            // special role as the nav-cancel / cascaded-back key.
        }

        ImGuiKey DIKToImGuiKey(std::uint32_t a_key) {
            switch (a_key) {
            case 0xC8: return ImGuiKey_UpArrow;
            case 0xD0: return ImGuiKey_DownArrow;
            case 0xCB: return ImGuiKey_LeftArrow;
            case 0xCD: return ImGuiKey_RightArrow;
            case 0x1C: return ImGuiKey_Enter;
            case 0x12: return ImGuiKey_Enter;   // E — Skyrim's activate key
            // Text-editing keys, so a typed value (double-click a value) is
            // actually editable and not just fillable.
            case 0x0E: return ImGuiKey_Backspace;
            case 0xD3: return ImGuiKey_Delete;
            case 0xC7: return ImGuiKey_Home;
            case 0xCF: return ImGuiKey_End;
            default:   return ImGuiKey_None;
            }
        }

        // Resolve the live shout binding per device, so it follows a remap.
        std::uint32_t ShoutKey(RE::INPUT_DEVICE a_device) {
            auto* cm = RE::ControlMap::GetSingleton();
            auto* ue = RE::UserEvents::GetSingleton();
            if (!cm || !ue) return 0xFFFFFFFFu;
            const auto key = cm->GetMappedKey(ue->shout, a_device);
            return key == 0xFF ? 0xFFFFFFFFu : key;   // never let kInvalid match a real code
        }

        // ── the panel ───────────────────────────────────────────────────────

    }   // ── the anonymous namespace PAUSES here ────────────────────────────
    // CloseBoard needs EXTERNAL linkage: the module split moved DrawFieldKit
    // into Board_FieldKit.cpp, and its [B]/Esc close path calls this. It stays
    // DEFINED here, unmoved, at MFO::Board scope (declared in Board_internal.h)
    // so the overlay-probe atomics it reports stay file-local to this TU. The
    // anonymous namespace RESUMES immediately after it; body indentation is left
    // exactly as it was so the split shows no reformatting.
        // Close the board AND open the input-swallow grace, so the button press
        // that closed it can't leak its release to the game (Tween menu). The
        // grace ends early on the first release; kCloseGraceMs is only the safety
        // cap. WALL-clock deadline (see g_closeGrace) so a missed release can't
        // swallow input for the ~16s the old frame-count cap allowed.
        void CloseBoard() {
            g_open.store(false);
            g_closeGrace.store((std::chrono::steady_clock::now() + kCloseGraceMs)
                                   .time_since_epoch().count());
            // ACCEPTANCE GATE: one line that names the state of every overlay
            // component, emitted on each board close. If this reads present>0 +
            // every hook "ok", the whole pipeline is proven from the deck log.
            // consume= names the CARRIER, not just the ControlMap edge. On the
            // trampoline path g_controlsBlocked is never set (SyncControlBlock is
            // a no-op there), so printing it alone would read "no" on the very
            // path that consumes MOST completely.
            spdlog::info("[overlay-probe] SUMMARY present={} resize={} wndproc={} imgui={} "
                         "hooks={} input kbd={} mouse={} pad={} consume={}",
                         g_probePresent.load(), g_probeResize.load(),
                         g_wndProcSwapped.load() ? "ok" : "no",
                         g_ready.load() ? "ok" : "no",
                         g_hooksInstalled.load() ? "ok" : "no",
                         g_probeKbd.load(), g_probeMouse.load(), g_probePad.load(),
                         g_inputTrampoline.load() ? "trampoline (array nulled)"
                             : (g_controlsBlocked.load() ? "controlmap yes" : "controlmap no"));
        }

    namespace {   // ── the anonymous namespace RESUMES ───────────────────────

        // The single-monitor problem: with the full panel open, input is
        // swallowed, so you cannot watch it WHILE fighting -- which is exactly
        // when rapport ticks and vitals move. This compact readout draws every
        // frame and takes NO input, so it can sit on screen during combat.
        void DrawHud(const Snapshot& snap) {
            const auto& io = ImGui::GetIO();
            // #56: margins from the top-right corner are MCM-adjustable so the
            // overlay can dodge another mod's HUD (default 12/12 = unchanged).
            // Clamp to the display so a big slider value can't push it off-screen
            // (the right pivot would otherwise vanish it on a narrow Deck screen).
            const float mx = std::clamp(static_cast<float>(Config::g_overlayX.load()),
                                        0.0f, std::max(0.0f, io.DisplaySize.x - 16.0f));
            const float my = std::clamp(static_cast<float>(Config::g_overlayY.load()),
                                        0.0f, std::max(0.0f, io.DisplaySize.y - 16.0f));
            ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - mx, my),
                                    ImGuiCond_Always, ImVec2(1.0f, 0.0f));
            ImGui::SetNextWindowBgAlpha(0.42f);
            const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                               ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                               ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs |
                               ImGuiWindowFlags_NoMove;

            if (ImGui::Begin("##mfohud", nullptr, flags)) {
                ImGui::TextDisabled("MFO");
                ImGui::SameLine();
                // SAY "session". This counter is rapport earned SINCE LOAD, and
                // it sits one line above each follower's LIFETIME rapport. Read
                // as "0 rap" next to a follower showing 5, it looks like the
                // mod lost the save (marth, 2026-07-21 -- exactly that report).
                // "0 eval" is the single most diagnostic number on screen: it
                // separates "no rule matched" from "the evaluator is dead".
                if (snap.evalTicks == 0) {
                    ImGui::SameLine();
                    ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.3f, 1.0f), "%s", Str::Get(Str::K::Hud_EvalNever));
                } else {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", Str::Fmt(Str::K::Hud_Eval, { snap.evalTicks, Str::Arg::F(snap.evalMs, 2) }).c_str());
                }
                ImGui::TextDisabled("%s", Str::Fmt(Str::K::Hud_Session,
                    { snap.kills, snap.rapport,
                      Str::Arg::F(snap.minutes > 0.01 ? snap.rapport * 60.0 / snap.minutes : 0.0, 0) }).c_str());
                ImGui::Separator();

                int shown = 0;
                // Name column by WIDTH, not bytes: "%-16s" padded by byte count,
                // so a multibyte (e.g. Japanese) name misaligned the strip.
                float nameColW = 0.0f;
                for (const auto& r : snap.rows)
                    if (r.active || r.away) nameColW = std::max(nameColW, ImGui::CalcTextSize(r.name.c_str()).x);
                for (const auto& r : snap.rows) {
                    if (!r.active && !r.away) continue;
                    ++shown;
                    const float nameX = ImGui::GetCursorPosX();
                    if (!r.active) {
                        // Town mode: away on an errand. Name + state only (he is unloaded: no bars, no distance).
                        ImGui::TextDisabled("%s", r.name.c_str());
                        ImGui::SameLine();
                        ImGui::SetCursorPosX(nameX + nameColW + ImGui::GetStyle().ItemSpacing.x);
                        ImGui::TextDisabled("%s", r.errand.empty() ? Str::Get(Str::K::Fk_StateAway) : r.errand.c_str());
                        continue;
                    }
                    ImGui::TextUnformatted(r.name.c_str());
                    ImGui::SameLine();
                    ImGui::SetCursorPosX(nameX + nameColW + ImGui::GetStyle().ItemSpacing.x);
                    // Activity strip: red C combat, green L looting, blue T trading.
                    // Persistent bracket slots (marth 2026-09-06): the bracket is
                    // ALWAYS drawn -- only the letter comes and goes -- so the strip's
                    // width never shifts as state changes. Empty slot = dim "[ ]",
                    // live slot = coloured "[C]"/"[L]"/"[T]", butted into [ ][ ][ ].
                    if (r.inCombat) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.35f, 1.0f), "%s", Str::Get(Str::K::Hud_GlyphCombat));
                    else            ImGui::TextDisabled("[ ]");
                    ImGui::SameLine(0.0f, 0.0f);
                    if (r.looting)  ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1.0f), "%s", Str::Get(Str::K::Hud_GlyphLooting));
                    else            ImGui::TextDisabled("[ ]");
                    ImGui::SameLine(0.0f, 0.0f);
                    if (r.trading)  ImGui::TextColored(ImVec4(0.45f, 0.6f, 1.0f, 1.0f), "%s", Str::Get(Str::K::Hud_GlyphTrading));
                    else            ImGui::TextDisabled("[ ]");
                    ImGui::SameLine();
                    ImGui::TextUnformatted(Str::Fmt(Str::K::Hud_RankTotal, { r.rank, r.rapport }).c_str());

                    const float w = 54.0f;
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.8f, 0.3f, 0.3f, 1.0f));
                    ImGui::ProgressBar(r.healthPct, ImVec2(w, 4.0f), "");
                    ImGui::PopStyleColor();
                    ImGui::SameLine(0.0f, 3.0f);
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.3f, 0.5f, 0.9f, 1.0f));
                    ImGui::ProgressBar(r.magickaPct, ImVec2(w, 4.0f), "");
                    ImGui::PopStyleColor();
                    ImGui::SameLine(0.0f, 3.0f);
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.4f, 0.8f, 0.4f, 1.0f));
                    ImGui::ProgressBar(r.staminaPct, ImVec2(w, 4.0f), "");
                    ImGui::PopStyleColor();
                    ImGui::SameLine();
                    ImGui::TextDisabled("%.0f", r.distance);
                    // Class line (bClassInfo): display only, read-only, empty = nothing drawn.
                    const std::string clsLine = ClassInfoLine(r.id);
                    if (!clsLine.empty()) {
                        ImGui::SetCursorPosX(nameX + 8.0f);
                        ImGui::TextDisabled("%s", clsLine.c_str());
                    }
                }
                if (shown == 0) ImGui::TextDisabled("%s", Str::Get(Str::K::Hud_NoFollowers));
            }
            ImGui::End();
        }

        // ── hooks ───────────────────────────────────────────────────────────
        struct WndProcHook {
            static LRESULT thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
                if (uMsg == WM_KILLFOCUS && g_ready.load()) {
                    std::scoped_lock lk(g_ioMx);
                    ImGui::GetIO().ClearInputKeys();
                }
                // TEXT INPUT. The Skyrim ButtonEvent sink delivers KEY codes, not
                // characters, so a text box (double-click a value to type it) got
                // no glyphs. WM_CHAR carries the translated character -- the same
                // path the game's console and name fields use, so it is always
                // pumped -- and ImGui wants it via AddInputCharacter. Only while
                // the panel is open, and only when a widget actually wants text,
                // so ordinary gameplay keypresses are never captured.
                // UNICODE (MFO-B560): this proc is installed with SetWindowLongPtrW,
                // so wParam is one UTF-16 code unit whatever the class charset
                // (user32 converts on dispatch). A supplementary character arrives
                // as two WM_CHARs (high then low surrogate); AddInputCharacterUTF16
                // pairs them itself. The game reads its queue with PeekMessageA, so
                // only characters in the process ANSI code page ever reach here.
                // WM_UNICHAR / WM_IME_CHAR are NOT fed: passed down, DefWindowProc
                // turns them into WM_CHAR, and feeding both would type twice.
                else if (uMsg == WM_CHAR && g_open.load() && g_ready.load()) {
                    std::scoped_lock lk(g_ioMx);
                    auto& io = ImGui::GetIO();
                    if (io.WantTextInput && wParam > 0 && wParam < 0x10000)
                        io.AddInputCharacterUTF16(static_cast<ImWchar16>(wParam));
                }
                // Dispatch through CallWindowProcW, never call func directly: when the
                // proc below us has the other charset (the game's own class is ANSI),
                // SetWindowLongPtrW hands back a WNDPROC HANDLE (a value like
                // 0xFFFF1409), not a function pointer, and only CallWindowProc can
                // dispatch it, translating the message to the charset that proc
                // expects (crash report 2026-11-07: EXCEPTION_ACCESS_VIOLATION at
                // 0x0000FFFF1409 with Community Shaders). W here because the install
                // is W: the CallWindowProc variant must match the form we received.
                return CallWindowProcW(func, hWnd, uMsg, wParam, lParam);
            }
            static inline WNDPROC func;
        };

        // ── overlay hook: runtime swapchain-vtable + input sink ──────────────
        // WHY THIS SHAPE (v1.1 version-fragility kill). The old overlay installed
        // THREE call-site trampolines (write_call<5>) at HARDCODED in-function
        // byte offsets: D3DInit (+0x9/0x275), DXGIPresent (+0x9), InputDispatch
        // (+0x7B). Address Library resolves each function BASE on every runtime
        // but NOT the byte offset of the instruction inside it, and those three
        // offsets were only ever measured on 1.6.1170, so on 1.5.x / 1.7.x they
        // were unverified and blamed for the load crash. This rewrite carries
        // ZERO game offsets for RENDERING, and made input version-independent
        // too -- but the input half of that trade was a bad one and is now
        // RETRACTED on 1.6.1170 and on 1.5.97, where the InputDispatch site has
        // since been disassembled and +0x7B PROVEN to be a whole E8 rel32 (see
        // InstallInputHook). "A sink plus ControlMap is behaviour-identical to
        // nulling the array" was false: it cost a hard crash (the SE-layout
        // ToggleControls, fixed in v2.0.2), then a partial block, then Favorites
        // still opening on d-pad up with the board up. Control flags cannot stop
        // what the old array null stopped by construction. So on 1.6.1170 and on
        // 1.5.97 the InputDispatch trampoline is back and this sink is not even registered; every other
        // runtime keeps the offset-free path described here, unchanged.
        // The rendering half stands on its own and is untouched:
        //   * Present (vtable slot 8) + ResizeBuffers (slot 13) are hooked on the
        //     LIVE IDXGISwapChain vtable. Those slots are frozen by the COM/DXGI
        //     ABI, identical on every Windows/D3D11 build regardless of the
        //     Skyrim version, which is exactly why validating on 1.6.1170
        //     generalizes to all runtimes. The swapchain is the SAME object the
        //     old code reached (BSGraphics::Renderer data.renderWindows[0].
        //     swapChain), so the pixels are byte-identical on 1.6.1170.
        //   * Input, on runtimes WITHOUT a verified +0x7B, rides a
        //     BSTEventSink<InputEvent*> on BSInputDeviceManager (CommonLib API,
        //     no offset) for READING every device incl. gamepad. Game input is
        //     CONSUMED by disabling controls (ControlMap), because a sink cannot
        //     null the event array the way the dispatch hook does. INCOMPLETE by
        //     construction -- see the retraction above.
        //   * The WndProc swap (LazyInit) carries text/focus on BOTH paths.
        //
        // PORTABLE UNIT (MAO/MEO copy verbatim): CreateRTV/ReleaseRTV, LazyInit,
        // SyncControlBlock, PresentThunk, ResizeBuffersThunk, HookSwapchainVtable,
        // TryInstallHooks, InputSink, InputDispatchHook, WriteThunkCall,
        // InstallInputHook, Install(). Only the two Draw* calls in PresentThunk
        // and the hotkeys in InputSink::Feed are mod-specific.

        using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
        using ResizeFn  = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT,
                                                      DXGI_FORMAT, UINT);

        std::atomic<IDXGISwapChain*> g_swapChain{ nullptr };   // the captured swapchain (probe)
        ID3D11RenderTargetView* g_rtv         = nullptr;   // backbuffer RTV for the overlay draw
        PresentFn               g_origPresent = nullptr;
        ResizeFn                g_origResize  = nullptr;
        std::once_flag          g_lazyOnce;
        constexpr std::uint64_t kProbeEveryN = 600;        // ~10s @60fps

        // The overlay draws at IDXGISwapChain::Present time, so it must bind the
        // backbuffer RTV itself (the old code piggybacked on Skyrim's own present
        // wrapper, which left one bound). Created in LazyInit + after every
        // ResizeBuffers, released before a resize.
        // A failure is logged ONCE (HRESULT) and never masked: the next resize
        // retries (g_rtv stays null), the draw path logs the consequence once.
        void CreateRTV(IDXGISwapChain* a_swap) {
            if (!g_device || g_rtv) return;
            static std::atomic<bool> s_failLogged{ false };
            ID3D11Texture2D* backBuffer = nullptr;
            HRESULT hr = a_swap->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
            const char* stage = "GetBuffer";
            if (SUCCEEDED(hr) && backBuffer) {
                hr = g_device->CreateRenderTargetView(backBuffer, nullptr, &g_rtv);
                stage = "CreateRenderTargetView";
            } else if (SUCCEEDED(hr)) {
                hr = E_POINTER;
            }
            if (backBuffer) backBuffer->Release();
            if ((FAILED(hr) || !g_rtv) && !s_failLogged.exchange(true))
                spdlog::error("[overlay-probe] RTV creation FAILED at {} (hr=0x{:08X}) -- the "
                              "overlay has no render target until the next ResizeBuffers retry",
                              stage, static_cast<std::uint32_t>(hr));
        }
        void ReleaseRTV() { if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; } }

        // Build the ImGui context + DX11/Win32 backends the first time Present
        // fires (device / context / swapchain are all live by then). This is the
        // old D3DInitHook body, verbatim, minus the trampoline plumbing.
        void LazyInit(IDXGISwapChain* a_swap) {
            g_swapChain.store(a_swap);
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            if (!renderer) { spdlog::error("[overlay-probe] no renderer -- Field Kit disabled"); return; }

            DXGI_SWAP_CHAIN_DESC sd{};
            if (FAILED(a_swap->GetDesc(&sd))) {
                spdlog::error("[overlay-probe] GetDesc failed -- Field Kit disabled");
                return;
            }

            // No casts: on the pinned NG these are already the real D3D types.
            g_device  = reinterpret_cast<ID3D11Device*>(renderer->data.forwarder);
            g_context = reinterpret_cast<ID3D11DeviceContext*>(renderer->data.context);
            if (!g_device || !g_context) {
                spdlog::error("[overlay-probe] no device/context -- Field Kit disabled");
                return;
            }
            spdlog::info("[overlay-probe] device={} context={} (non-null)",
                         static_cast<void*>(g_device), static_cast<void*>(g_context));

            ImGui::CreateContext();
            auto& io = ImGui::GetIO();
            io.IniFilename = nullptr;    // never write imgui.ini into the game dir
            // Windows move ONLY by their title bar, and resize from any edge (marth).
            // ResizeFromEdges already defaults true in 1.92.8, set explicitly so a
            // future ImGui bump cannot flip it. The HUD is unaffected: it carries
            // NoMove + NoDecoration (includes NoResize) + NoInputs.
            io.ConfigWindowsMoveFromTitleBarOnly = true;
            io.ConfigWindowsResizeFromEdges      = true;
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
            // LOAD-BEARING: gamepad nav needs NavEnableGamepad AND HasGamepad. Our
            // vendored backend compiles its XInput poll out (v1.0.59), so this
            // init-time set persists and the sink-fed Gamepad* keys drive nav.
            io.BackendFlags |= ImGuiBackendFlags_HasGamepad;

            // Bake real typefaces at backbuffer scale (MEO parity). MUST run
            // before the DX11 backend builds the atlas. Files optional.
            {
                const float uiScale = std::max(1.0f,
                    static_cast<float>(sd.BufferDesc.Height) / 1080.0f);
                namespace fs = std::filesystem;
                constexpr const char* kBodyTTF = "Data/SKSE/Plugins/MFO/fonts/body.ttf";
                constexpr const char* kHeadTTF = "Data/SKSE/Plugins/MFO/fonts/head.ttf";
                // CJK fallback (Noto Sans JP, OFL). Optional. The game hands us
                // names as UTF-8, and body/head carry no CJK glyphs, so on a
                // Japanese install every name drew as the missing-glyph box.
                // Merged into each face RIGHT AFTER that face is added (MergeMode
                // targets Fonts.back()), with SizePixels 0 so it bakes at the
                // host face's size. Latin still resolves in the host face first.
                constexpr const char* kCjkOTF = "Data/SKSE/Plugins/MFO/fonts/cjk.otf";
                const bool haveCjk = fs::exists(kCjkOTF);
                int cjkMerged = 0;
                const auto mergeCjk = [&](ImFont* a_host) {
                    if (!a_host || !haveCjk) return;
                    ImFontConfig cfg;
                    cfg.MergeMode = true;
                    if (io.Fonts->AddFontFromFileTTF(kCjkOTF, 0.0f, &cfg)) ++cjkMerged;
                };
                if (fs::exists(kBodyTTF)) {
                    g_fontBody = io.Fonts->AddFontFromFileTTF(kBodyTTF, std::floor(19.0f * uiScale));
                    mergeCjk(g_fontBody);
                }
                if (fs::exists(kHeadTTF)) {
                    g_fontHead = io.Fonts->AddFontFromFileTTF(kHeadTTF, std::floor(27.0f * uiScale));
                    mergeCjk(g_fontHead);
                }
                if (!g_fontHead) g_fontHead = g_fontBody;   // head falls back to body, not default
                spdlog::info("[overlay-probe] fonts: body={} head={} (scale {:.2f})",
                             g_fontBody ? "ok" : "default", g_fontHead ? "ok" : "default", uiScale);
                if (haveCjk)
                    spdlog::info("[overlay-probe] cjk fallback font: loaded, merged into {} face(s) ({})",
                                 cjkMerged, kCjkOTF);
                else
                    spdlog::info("[overlay-probe] cjk fallback font: absent ({}) -- Japanese "
                                 "names will draw as boxes", kCjkOTF);
            }

            if (!ImGui_ImplWin32_Init(sd.OutputWindow) ||
                !ImGui_ImplDX11_Init(g_device, g_context)) {
                spdlog::error("[overlay-probe] ImGui backend init FAILED -- Field Kit disabled");
                return;
            }

            // WndProc swap: the sole window-message input path (text glyphs via
            // WM_CHAR, focus loss via WM_KILLFOCUS). Installed with the Unicode
            // API (MFO-B560) so WM_CHAR arrives as UTF-16, and dispatched down
            // with CallWindowProcW (see WndProcHook). Never removed (no uninstall).
            const bool belowUnicode = IsWindowUnicode(sd.OutputWindow) != FALSE;
            WndProcHook::func = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(sd.OutputWindow, GWLP_WNDPROC,
                                  reinterpret_cast<LONG_PTR>(WndProcHook::thunk)));
            g_wndProcSwapped.store(WndProcHook::func != nullptr);
            spdlog::info("[overlay-probe] wndproc swapped (old={} captured, unicode api; "
                         "proc below {}, ansi code page {})",
                         reinterpret_cast<void*>(WndProcHook::func),
                         belowUnicode ? "unicode" : "ansi", GetACP());

            g_bbW = static_cast<float>(sd.BufferDesc.Width);
            g_bbH = static_cast<float>(sd.BufferDesc.Height);
            CreateRTV(a_swap);

            g_ready.store(true);
            spdlog::info("[overlay-probe] imgui backend initialized -- Field Kit ready ({}x{})",
                         sd.BufferDesc.Width, sd.BufferDesc.Height);
        }

        // Consume game input while the board is open. A BSTEventSink cannot null
        // the shared event array (the old InputDispatch trampoline did), so we
        // disable the gameplay/menu control categories instead. Edge-triggered off
        // (board open || close-grace still running) and driven from Present every
        // frame, so controls re-enable the instant the grace window ends even when
        // no further input arrives (matching the old grace, which swallowed the
        // closing button's release so it could not leak to the game -> Tween menu).
        // ControlMap mutation is main-thread only, so it rides MainThread::Post.
        void SyncControlBlock() {
            // TRAMPOLINE PATH: the InputDispatch trampoline nulls the event array,
            // so the game already sees nothing and there is nothing left for this
            // to consume. DO NOT also drive ControlMap here. Two mechanisms
            // fighting over one input stream is what produced the v2.0.0-2.0.3
            // regressions, and the flag write is not free (a Post per edge plus a
            // SendEvent inside the engine's ToggleControls). The function and its
            // ABI note below stay in place for the runtimes that still use it.
            if (g_inputTrampoline.load()) return;

            const bool graceOn = g_closeGrace.load() != 0 &&
                std::chrono::steady_clock::now().time_since_epoch().count() < g_closeGrace.load();
            const bool want = g_open.load() || graceOn;
            if (want == g_controlsBlocked.load()) return;
            g_controlsBlocked.store(want);
            MainThread::Post([want]() {
                auto* cm = RE::ControlMap::GetSingleton();
                if (!cm) return;
                using F = RE::ControlMap::UEFlag;
                // EVERY category, deliberately. Through v1.1.4 the overlay consumed
                // input with a call-site trampoline on the input dispatch, which
                // NULLED THE EVENT ARRAY -- it blocked everything, unconditionally.
                // 5c0957c replaced that trampoline (its hardcoded in-function byte
                // offsets only lined up on 1.6.1170 and crashed 1.5.x/1.7.x at load)
                // with a BSTEventSink, which can only OBSERVE, and substituted this
                // ControlMap toggle for the consumption. That substitution silently
                // narrowed "block everything" to "block the nine categories we
                // happened to name": kConsole, kJumping and kVATS were left live, so
                // input mapped to them still reached the game while the board was
                // open. Naming all twelve restores v1.1.4's semantics without
                // reinstating any game offset. If a category is ever deliberately
                // left out, say WHY here -- an unexplained omission is this bug.
                const auto flags = static_cast<F>(
                    static_cast<std::uint32_t>(F::kMovement)  | static_cast<std::uint32_t>(F::kLooking)  |
                    static_cast<std::uint32_t>(F::kActivate)  | static_cast<std::uint32_t>(F::kMenu)     |
                    static_cast<std::uint32_t>(F::kConsole)   | static_cast<std::uint32_t>(F::kPOVSwitch)|
                    static_cast<std::uint32_t>(F::kFighting)  | static_cast<std::uint32_t>(F::kSneaking) |
                    static_cast<std::uint32_t>(F::kMainFour)  | static_cast<std::uint32_t>(F::kWheelZoom)|
                    static_cast<std::uint32_t>(F::kJumping)   | static_cast<std::uint32_t>(F::kVATS));
                // ────────────────────────────────────────────────────────────
                // DO NOT call RE::ControlMap::ToggleControls HERE. This is the
                // worked example for engineering principle 6 -- "COMMONLIB
                // DECLARATIONS ARE NOT ABI-TRUSTWORTHY". The pinned
                // CommonLibSSE-NG 3.7.0 ControlMap.h is an *SE 1.5.97* layout and
                // its ToggleControls is not a call into the engine at all: it is
                // an inline C++ REIMPLEMENTATION that writes the member the header
                // calls `enabledControls`. That member's offset is wrong on our
                // runtime, so the reimplementation writes the wrong field.
                //
                //   UserEvents.h says INPUT_CONTEXT_ID::kTotal == 17. On
                //   1.6.1130+ there are EIGHTEEN input contexts, so every member
                //   after `controlMap[]` sits 8 bytes later:
                //
                //     member                 header (SE, 17)   runtime (AE, 18)
                //     controlMap[]             0x60              0x60   (same)
                //     linkedMappings           0xE8              0xF0
                //     contextPriorityStack     0x100             0x108
                //       .data                  0x100             0x108
                //       .capacity              0x108             0x110
                //       .size                  0x110             0x118
                //     enabledControls          0x118             0x120
                //     unk11C                   0x11C             0x124
                //
                //   So the header's `enabledControls` at +0x118 IS
                //   `contextPriorityStack.size` on this runtime. With our mask
                //   0x3EF (= 1007) every board OPEN did `size &= ~0x3EF` (1 -> 0)
                //   and every board CLOSE did `size |= 0x3EF` (-> 1007). The
                //   engine's per-frame user-event mapping pass (AE id 68542,
                //   0x140CD4F70) then walks a 1007-deep context stack out of a
                //   buffer holding one or two entries -- `mov eax,[rdi+0x118]`,
                //   `rbx = [rdi+0x108] + (size-1)*4`, `movsxd rax,[rbx]`,
                //   `mov r13,[rdi+rax*8+0x60]` -- and that last load is the AV at
                //   SkyrimSE.exe+0CD509D. (Field-reproduced 2026-09-08/09, ~6 min
                //   into a session, same save, after 30+ previously clean hours.)
                //   The same corruption is also a latent out-of-bounds WRITE: the
                //   next PushInputContext runs with size >= capacity and writes
                //   past the buffer. Calling the engine removes both.
                //
                // Call the engine's own ToggleControls instead. Signature and ids
                // are VERIFIED against the disassembled binaries, not the header:
                //   AE id 68545 -> 0xCD5650 (versionlib-1-6-1170-0)
                //   SE id 67245 -> 0xC11C60 (version-1-5-97-0)
                // Both disassemble to the same body: (rcx=this, edx=flags,
                // r8b=enable, r9b=storeState), writing enabledControls
                // (SE +0x118 / AE +0x120) and, when storeState, unk11C
                // (SE +0x11C / AE +0x124), then SendEvent on the BSTEventSource
                // at +0x08. storeState=true reproduces exactly what the header's
                // inline version did to unk11C, so behaviour is unchanged.
                //
                // VR: RelocationID's two-arg form mirrors the SE id into the VR
                // slot, and no VR id has been verified. The overlay already
                // REFUSES VR in Install() before any hook is placed, so
                // PresentThunk (and therefore this function-local static) can
                // never run there -- the explicit guard below is the same
                // belt-and-suspenders `Probe.cpp:34` uses for an unsourced VR id,
                // so a future caller of SyncControlBlock cannot resolve 67245
                // against the VR address library and call into garbage.
                //
                // Input consumption is UNCHANGED by using the correct field: the
                // mapping pass blanks `userEvent` when
                // (enabledControls & mapping.flags) != mapping.flags, which is what
                // stops the GAME reacting, while MFO's own InputSink matches on
                // ButtonEvent::GetIDCode() only (`:682`, `:710`, `:728`, `:749`,
                // `:785` -- it never reads `userEvent`), so the board keeps seeing
                // every key and pad button while it is open.
                // ────────────────────────────────────────────────────────────
                if (!Runtime::Known()) return;   // G1: exact builds only (was VR-only) -- refuse, never guess
                using ToggleFn = void(RE::ControlMap*, RE::UserEvents::USER_EVENT_FLAG,
                                      bool a_enable, bool a_storeState);
                static REL::Relocation<ToggleFn> toggle{ REL::RelocationID(67245, 68545) };
                // mit-3.7 F1: refuse the call (logged once) unless the self-check
                // verified this address. This path runs only where the input
                // trampoline is not in, so it is the one that sees unverified builds.
                static const bool toggleVerified = Runtime::SeatVerified(toggle.address(), "Board.ToggleControls");
                if (!toggleVerified) return;
                // storeState=TRUE (review-debt fix of 6d3e9c5, 2026-10-01). With
                // storeState the engine updates the SAVED control state at +0x124
                // (SE +0x11C) only when one is ACTIVE (not kInvalid) -- it never
                // creates one (mit-3.7 fork ControlMap.h, written from the
                // disassembly of 67245/68545). So true keeps a menu's saved state
                // CONSISTENT with our toggle, which is what we need: with false, a
                // menu that opens over the board (forcegreet, script MessageBox)
                // saves the board-disabled controls, the board's close re-enables
                // only the live field, and the menu's close then restores its
                // saved, still-disabled state -- movement, menus and console dead,
                // with no further edge for SyncControlBlock to repair. The old
                // "false" rationale (never write a field we had not written) was
                // backwards: the engine's own guard already confines the write to a
                // saved state that exists. [DISASM-confirm pending: which menus set
                // +0x124, and the kInvalid guard inside 67245/68545, per the review.]
                toggle(cm, flags, !want, true);   // want -> disable, else re-enable
            });
        }

        // Logged refusal (no rebuild): if the game's CURRENT swapchain is not the one
        // LazyInit captured (fullscreen/borderless toggle, device reset, upscaler),
        // the overlay cannot render onto it. Say so loudly, once per new swapchain.
        // Render thread only (statics are unsynchronised on purpose). Read-only on
        // the renderer, only reached for a swapchain that is not g_swapChain.
        void ReportSwapchainChange(IDXGISwapChain* a_this) {
            static IDXGISwapChain* s_reported = nullptr;
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            IDXGISwapChain* cur = renderer ? reinterpret_cast<IDXGISwapChain*>(renderer->data.renderWindows[0].swapChain) : nullptr;
            IDXGISwapChain* old = g_swapChain.load();
            if (!old || a_this != cur || a_this == s_reported) return;
            s_reported = a_this;
            // Make the refusal real: with no overlay on screen the board must not
            // be able to lock controls. Toggle and IsAvailable now bail.
            g_ready.store(false);
            if (g_open.load()) CloseBoard();
            spdlog::error("[overlay-probe] swapchain changed (old={} new={}) -- overlay DISABLED "
                          "(re-acquire not implemented), board closed if it was open",
                          static_cast<void*>(old), static_cast<void*>(a_this));
        }

        // The overlay's render frame + input consume-sync. Hooked into vtable slot
        // 8. We draw ImGui onto the current backbuffer, THEN call the original
        // Present (the standard swapchain-hook order; the old code hooked Skyrim's
        // higher-level present wrapper so it drew after -- steady-state pixels are
        // identical). Runs on the render thread, install-once.
        HRESULT STDMETHODCALLTYPE PresentThunk(IDXGISwapChain* a_this, UINT a_sync, UINT a_flags) {
            // The slot-8 patch sits on a vtable shared by every swapchain of this
            // class. Init binds only to the GAME's swapchain (renderWindows[0]); a
            // null one or any other presenter never initialises anything.
            if (!g_swapChain.load()) {
                auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
                IDXGISwapChain* game = renderer ? reinterpret_cast<IDXGISwapChain*>(renderer->data.renderWindows[0].swapChain) : nullptr;
                if (game && a_this == game)
                    std::call_once(g_lazyOnce, [&] { LazyInit(a_this); });
            }
            // Presents keep arriving but none from the game's swapchain: say so
            // loudly ONCE instead of staying silent (the declared refusal stands).
            if (!g_swapChain.load()) {
                static int s_foreign = 0;   // render thread only
                if (++s_foreign == 300) {
                    auto* r = RE::BSGraphics::Renderer::GetSingleton();
                    spdlog::error("[overlay-probe] {} presents seen but none from the game's swapchain "
                                  "(presenter={} game={}) -- overlay NOT initialised, Field Kit disabled",
                                  s_foreign, static_cast<void*>(a_this),
                                  static_cast<void*>(r ? r->data.renderWindows[0].swapChain : nullptr));
                }
            }

            SyncControlBlock();   // EVERY present (its only caller) -- drives the grace-expiry re-enable

            const bool wantPanel = g_open.load();
            FlushBoardWindowMemory(wantPanel);
            // Any swapchain we did not capture goes straight through, untouched.
            if (a_this != g_swapChain.load()) {
                if (!g_ready.load() && g_open.load()) CloseBoard();   // Toggle raced the disable
                ReportSwapchainChange(a_this);
                return g_origPresent(a_this, a_sync, a_flags);
            }
            const bool wantHud   = g_hud.load();
            if (g_ready.load() && (wantPanel || wantHud)) {
                // Copy the snapshot BEFORE the IO lock (#6: never nested).
                Snapshot snap;
                {
                    std::scoped_lock snapLk(g_snapMx);
                    snap = g_snapshot;
                }
                std::scoped_lock lk(g_ioMx);

                if (!g_rtv) CreateRTV(a_this);   // retry (logs its failure once)

                ImGui::GetIO().MouseDrawCursor = wantPanel;

                ImGui_ImplDX11_NewFrame();
                ImGui_ImplWin32_NewFrame();

                // MUST sit between the two NewFrame calls (ENGINE_NOTES §9).
                if (g_bbW > 0.0f) ImGui::GetIO().DisplaySize = ImVec2(g_bbW, g_bbH);
                if (g_bbH > 0.0f)
                    ImGui::GetIO().FontGlobalScale =
                        g_fontBody ? 1.0f : std::max(1.0f, g_bbH / 1080.0f);

                // ONE cursor position source. ImGui_ImplWin32_NewFrame (above) has
                // already queued the OS cursor (GetCursorPos fallback: our WndProc
                // never feeds the backend a WM_MOUSEMOVE, so it runs every frame)
                // behind the raw-delta position Feed() queued, so the drawn cursor
                // and the click point flipped between two positions (the "double
                // cursor" + misclicks). Re-assert the raw-delta position LAST so it
                // is the final event of every frame while the panel is up. The
                // cursorInit flag is still consumed here (open-time first position).
                if (g_cursorInit.exchange(false) || wantPanel) {
                    ImGui::GetIO().AddMousePosEvent(g_cursorX.load(), g_cursorY.load());
                }

                ImGui::NewFrame();
                if (wantHud)   DrawHud(snap);
                if (wantPanel) DrawFieldKit(snap);
                ImGui::EndFrame();
                ImGui::Render();
                if (g_rtv) {
                    g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
                } else {
                    static std::atomic<bool> s_noRtvLogged{ false };
                    if (!s_noRtvLogged.exchange(true))
                        spdlog::error("[overlay-probe] no RTV -- drawing onto whatever target is "
                                      "bound, which may not be the presented backbuffer (retry "
                                      "happens on the next ResizeBuffers)");
                }
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

                const auto n = g_probePresent.fetch_add(1) + 1;
                if (n % kProbeEveryN == 0)
                    spdlog::info("[overlay-probe] present frames={} (rendering)", n);
            }

            return g_origPresent(a_this, a_sync, a_flags);
        }

        // Backbuffer resize (vtable slot 13). Drop the RTV, let the engine resize,
        // then rebuild the RTV and the cached backbuffer size. Same render thread
        // as Present (not nested), so the io lock is uncontended here.
        HRESULT STDMETHODCALLTYPE ResizeBuffersThunk(IDXGISwapChain* a_this, UINT a_count,
                                                     UINT a_w, UINT a_h, DXGI_FORMAT a_fmt,
                                                     UINT a_flags) {
            // Shared vtable: a swapchain we did not capture must not lose our RTV.
            if (a_this != g_swapChain.load()) return g_origResize(a_this, a_count, a_w, a_h, a_fmt, a_flags);
            {
                std::scoped_lock lk(g_ioMx);
                ReleaseRTV();
            }
            const HRESULT hr = g_origResize(a_this, a_count, a_w, a_h, a_fmt, a_flags);
            {
                std::scoped_lock lk(g_ioMx);
                if (g_ready.load()) CreateRTV(a_this);
                if (a_w != 0 && a_h != 0) {
                    g_bbW = static_cast<float>(a_w);
                    g_bbH = static_cast<float>(a_h);
                }
            }
            const auto n = g_probeResize.fetch_add(1) + 1;
            spdlog::info("[overlay-probe] ResizeBuffers fired #{} ({}x{})", n, a_w, a_h);
            return hr;
        }

        // Swap vtable slots 8 (Present) and 13 (ResizeBuffers) on the live
        // IDXGISwapChain. Both indices are frozen by the COM/DXGI ABI, so this is
        // version-independent -- no Address Library id, no in-function offset.
        bool HookSwapchainVtable(IDXGISwapChain* a_swap) {
            void** vtbl = *reinterpret_cast<void***>(a_swap);
            auto patch = [](void** slot, void* hook, void** orig) -> bool {
                DWORD prot = 0;
                if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &prot)) return false;
                *orig = *slot;
                *slot = hook;
                VirtualProtect(slot, sizeof(void*), prot, &prot);
                return true;
            };
            const bool okP = patch(&vtbl[8],  reinterpret_cast<void*>(&PresentThunk),
                                   reinterpret_cast<void**>(&g_origPresent));
            const bool okR = patch(&vtbl[13], reinterpret_cast<void*>(&ResizeBuffersThunk),
                                   reinterpret_cast<void**>(&g_origResize));
            spdlog::info("[overlay-probe] swapchain={} present-hook(slot8)={} resize-hook(slot13)={}",
                         static_cast<void*>(a_swap), okP ? "ok" : "FAIL", okR ? "ok" : "FAIL");
            return okP && okR;
        }

        // Poll for the live swapchain (it may not be up the instant Install runs
        // at kDataLoaded), then install the vtable hooks once. Bounded retries so
        // a genuinely absent swapchain can't spin the task queue forever.
        void TryInstallHooks() {
            if (g_hooksInstalled.load()) return;
            static std::atomic<int> s_attempts{ 0 };
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            IDXGISwapChain* swap = renderer ? reinterpret_cast<IDXGISwapChain*>(renderer->data.renderWindows[0].swapChain) : nullptr;
            if (!swap) {
                if (s_attempts.fetch_add(1) < 600) {   // ~ generous startup grace
                    SKSE::GetTaskInterface()->AddTask([] { TryInstallHooks(); });
                } else {
                    spdlog::error("[overlay-probe] swapchain never appeared -- Field Kit disabled");
                }
                return;
            }
            spdlog::info("[overlay-probe] swapchain acquired (non-null) after {} poll(s) -- hooking vtable",
                         s_attempts.load());
            if (HookSwapchainVtable(swap)) g_hooksInstalled.store(true);
        }

        // ── input: the board's ONE translation body, two carriers ───────────
        // Feed() below is the whole engine-side input translation (hotkeys, close
        // grace, ImGui feed). It is carried by exactly one of two things,
        // never both (see g_inputTrampoline):
        //
        //   * InputDispatchHook::thunk on 1.6.1170 and 1.5.97. It calls Feed() and, when
        //     Feed() returns true, NULLS the caller's head pointer so the batch
        //     never reaches the engine's own sinks. This is the v1.1.4 mechanism,
        //     restored.
        //   * InputSink::ProcessEvent everywhere else. Same stream, same Feed(),
        //     but a sink cannot null the array, so its consume comes from
        //     SyncControlBlock (ControlMap) and is only as complete as the
        //     control flags are.
        //
        // Both carriers run on the input thread, so Feed() has always been
        // written for it (atomics + the g_ioMx IO lock).
        class InputSink final : public RE::BSTEventSink<RE::InputEvent*> {
        public:
            static InputSink* GetSingleton() { static InputSink s; return &s; }

            // TRUE = the board has taken this batch and the carrier must consume
            // it. Only the trampoline carrier can actually act on that.
            static bool Feed(RE::InputEvent* const* a_events) {

                // THE FOCUS HOTKEY IS HANDLED BEFORE THE PANEL CHECK, and that is
                // the entire point: a menu button cannot be a target picker,
                // because opening the menu takes the mouse and freezes the
                // crosshair you were supposed to be aiming. This runs while the
                // panel is CLOSED and never consumes -- the default key is unbound
                // in vanilla, so the game can have it.
                if (a_events && !g_open.load()) {
                    const int fk = Config::g_focusKey.load();
                    if (fk != 0) {
                        for (auto* e = *a_events; e; e = e->next) {
                            if (e->eventType != RE::INPUT_EVENT_TYPE::kButton) continue;
                            auto* b = static_cast<RE::ButtonEvent*>(e);
                            if (!b->IsDown()) continue;                 // edge only
                            if (b->device.get() != RE::INPUT_DEVICE::kKeyboard) continue;
                            if (static_cast<int>(b->GetIDCode()) != fk) continue;
                            // SEV-1: FocusOnCrosshair reads follower membership; run its
                            // deferred body under PumpTickGate like every MFO AddTask body
                            // so a revert/save draining the pump makes it bail (#4).
                            const auto epoch = MFO::Diagnostics::CurrentPumpEpoch();
                            SKSE::GetTaskInterface()->AddTask([epoch]() {
                                MFO::Diagnostics::PumpTickGate gate(epoch);
                                if (!gate) return;
                                Probe::FocusOnCrosshair();
                            });
                        }
                    }

                    // INTERFACE HOTKEYS (iBoardKey / iHudKey, <= 0 = unbound). Same
                    // shape as the focus key, panel CLOSED and never consuming.
                    // The board key OPENS the board here; while it is open the
                    // keyboard case below closes it (this block does not run then,
                    // so one press is exactly one toggle).
                    {
                        const int bk = Config::g_boardKey.load();
                        const int hk = Config::g_hudKey.load();
                        // Not while a menu/console/text field owns the keyboard
                        // (GameIsPaused): a bound letter typed into the console, a
                        // SkyUI search box or a naming dialog must not open the board
                        // or flip the HUD.
                        auto* ui = RE::UI::GetSingleton();
                        const bool menuUp = ui && ui->GameIsPaused();
                        if ((bk > 0 || hk > 0) && !menuUp) {
                            for (auto* e = *a_events; e; e = e->next) {
                                if (e->eventType != RE::INPUT_EVENT_TYPE::kButton) continue;
                                auto* b = static_cast<RE::ButtonEvent*>(e);
                                if (!b->IsDown()) continue;                 // edge only
                                if (b->device.get() != RE::INPUT_DEVICE::kKeyboard) continue;
                                const int code = static_cast<int>(b->GetIDCode());
                                if (bk > 0 && code == bk) {
                                    // The same request the Field Orders power makes (Diagnostics.cpp): the next worker
                                    // tick publishes the snapshot and toggles the board INSIDE its body (behind the tick
                                    // gate), never in an AddTask closure of its own. One atomic store on the input thread.
                                    MFO::Diagnostics::RequestBoardToggle(/*a_fromHotkey*/ true);
                                } else if (hk > 0 && code == hk) {
                                    ToggleHud();   // a bare atomic flip, safe on the input thread
                                }
                            }
                        }
                    }

                    // PROGRESSION PROBE HOTKEY (dev-only, bProgProbe=0 for everyone
                    // else). The probe MUTATES engine state (AddPerk /
                    // SetBaseActorValue) so it rides MainThread::Post, never AddTask
                    // -- AddTask drains on a job worker in this runtime (§0.37).
                    if (Config::g_progProbe.load()) {
                        const int pk = Config::g_progProbeKey.load();
                        if (pk != 0) {
                            for (auto* e = *a_events; e; e = e->next) {
                                if (e->eventType != RE::INPUT_EVENT_TYPE::kButton) continue;
                                auto* b = static_cast<RE::ButtonEvent*>(e);
                                if (!b->IsDown()) continue;                 // edge only
                                if (b->device.get() != RE::INPUT_DEVICE::kKeyboard) continue;
                                if (static_cast<int>(b->GetIDCode()) != pk) continue;
                                MainThread::Post([]() { ProgProbe::OnHotkey(); });
                            }
                        }
                    }

                    // PROGRESSION ALLOCATOR HARNESS HOTKEY (dev-only,
                    // bProgHarness=0 for everyone else). Same shape; mutates engine
                    // state so it rides MainThread::Post. The verb comes from the
                    // addon's MFOP_DevCmd GLOB (console-set) -- see progression/ProgAllocator.h.
                    if (Config::g_progHarness.load()) {
                        const int hk = Config::g_progHarnessKey.load();
                        if (hk != 0) {
                            for (auto* e = *a_events; e; e = e->next) {
                                if (e->eventType != RE::INPUT_EVENT_TYPE::kButton) continue;
                                auto* b = static_cast<RE::ButtonEvent*>(e);
                                if (!b->IsDown()) continue;                 // edge only
                                if (b->device.get() != RE::INPUT_DEVICE::kKeyboard) continue;
                                if (static_cast<int>(b->GetIDCode()) != hk) continue;
                                MainThread::Post([]() { ProgAllocator::OnHarnessHotkey(); });
                            }
                        }
                    }

                    // CSTY RE-ASSERT A/B TOGGLE HOTKEY (Docs/SPEC-COMBATSTYLE-
                    // SOURCEGATE.md). Same shape as the keys above, but the
                    // toggle itself is a bare atomic bool CombatStyle::ApplyTick
                    // already reads with memory_order_relaxed -- no engine
                    // mutation, so this flips it in place rather than routing
                    // through MainThread::Post/AddTask. Lets marth flip
                    // bCstyReassert mid-battle to A/B the positioning stutter.
                    {
                        const int ck = Config::g_cstyReassertKey.load();
                        if (ck != 0) {
                            for (auto* e = *a_events; e; e = e->next) {
                                if (e->eventType != RE::INPUT_EVENT_TYPE::kButton) continue;
                                auto* b = static_cast<RE::ButtonEvent*>(e);
                                if (!b->IsDown()) continue;                 // edge only
                                if (b->device.get() != RE::INPUT_DEVICE::kKeyboard) continue;
                                if (static_cast<int>(b->GetIDCode()) != ck) continue;
                                const bool now = !Config::g_cstyReassert.load();
                                Config::g_cstyReassert.store(now);
                                spdlog::info("[wstyle] bCstyReassert HOTKEY -> {}", now ? "ON (re-assert every tick)"
                                                                                        : "OFF (one-shot stance + equip gate only)");
                            }
                        }
                    }
                }

                // CLOSE GRACE: the board just closed (g_open false) but we are
                // still inside the swallow window. Eat every event so the button
                // PRESS that closed the board cannot leak its release (or a held
                // edge) to the game and pop the Tween menu. End the grace the
                // instant we see a release, so the dead window is only as long as
                // the closing button is held.
                // Returning TRUE swallows the batch on the trampoline path (v1.1.4
                // behaviour). On the sink path the return is ignored and the
                // consume comes from ControlMap staying disabled until the grace
                // ends -- SyncControlBlock re-enables on the next frame.
                if (a_events && !g_open.load() && g_closeGrace.load() != 0 &&
                    std::chrono::steady_clock::now().time_since_epoch().count() < g_closeGrace.load()) {
                    for (auto* e = *a_events; e; e = e->next)
                        if (e->eventType == RE::INPUT_EVENT_TYPE::kButton &&
                            !static_cast<RE::ButtonEvent*>(e)->IsDown()) { g_closeGrace.store(0); break; }
                    return true;
                }

                if (!g_ready.load() || !g_open.load() || !a_events) {
                    return false;   // board is not up: the game gets its input
                }

                std::scoped_lock ioLk(g_ioMx);
                auto& io = ImGui::GetIO();

                for (auto* e = *a_events; e; e = e->next) {
                    if (e->eventType == RE::INPUT_EVENT_TYPE::kButton) {
                        auto* b = static_cast<RE::ButtonEvent*>(e);
                        // Skyrim re-fires button events every input frame while a
                        // key is HELD. Filter to real edges (MEO's filter, verbatim).
                        if (!b->IsDown() && !b->IsUp()) continue;
                        const auto code = b->GetIDCode();
                        const bool down = b->IsDown();

                        switch (b->device.get()) {
                        case RE::INPUT_DEVICE::kMouse:
                            g_probeMouse.fetch_add(1);
                            if (code <= 4) io.AddMouseButtonEvent(static_cast<int>(code), down);
                            else if ((code == 8 || code == 9) && down)
                                io.AddMouseWheelEvent(0.0f, code == 8 ? 1.0f : -1.0f);
                            break;

                        case RE::INPUT_DEVICE::kKeyboard:
                            g_probeKbd.fetch_add(1);
                            if (code == 0x01 || code == 0x0F) {          // Esc / Tab
                                // Forward Escape (both edges) so ImGui's keyboard
                                // nav-cancel closes an open picker and the render
                                // thread's resolver sees the press. The board-close
                                // decision is made THERE (off IsKeyPressed).
                                io.AddKeyEvent(ImGuiKey_Escape, down);
                            } else if (code == ShoutKey(RE::INPUT_DEVICE::kKeyboard)) {
                                // Close on RELEASE. Closing on the press leaks the
                                // release to the game, which re-casts the power and
                                // instantly reopens.
                                if (down) g_shoutDownSeen = true;
                                else if (g_shoutDownSeen.exchange(false)) g_wantClose = true;
                            } else if (Config::g_boardKey.load() > 0 &&
                                       static_cast<int>(code) == Config::g_boardKey.load()) {
                                // iBoardKey closes the open board on RELEASE, exactly like
                                // the shout key: both edges are consumed here (never
                                // forwarded, never leaked to the game), and the release
                                // of the OPENING press cannot close it because the flag is
                                // only set by a press seen while open.
                                if (down) { if (!io.WantTextInput) g_boardKeyDownSeen = true; }
                                else if (g_boardKeyDownSeen.exchange(false)) g_wantClose = true;
                            } else if (auto k = DIKToImGuiKey(code); k != ImGuiKey_None) {
                                io.AddKeyEvent(k, down);
                            }
                            break;

                        case RE::INPUT_DEVICE::kGamepad:
                            g_probePad.fetch_add(1);
                            if (static_cast<RE::BSWin32GamepadDevice::Key>(code) ==
                                    RE::BSWin32GamepadDevice::Key::kB) {
                                // CASCADED BACK. THIS SINK is B's one and only
                                // source (v1.0.59): forward it as GamepadFaceRight,
                                // ImGui's nav-cancel, off Skyrim's ButtonEvent
                                // stream -- the stream that survives Steam Input's
                                // kb<->pad mode flips, unlike the Win32 backend's
                                // XInput poll (compiled out on the vendored backend
                                // TU). ImGui nav-cancel closes the innermost picker
                                // at NewFrame; the render-thread resolver decides the
                                // board close off this same keypress.
                                io.AddKeyEvent(ImGuiKey_GamepadFaceRight, down);
                            } else if (auto k = GamepadToImGuiKey(code); k != ImGuiKey_None) {
                                // R1 -> GamepadR1 becomes the in-board party-switch
                                // while open (the opening R1 press was seen while
                                // CLOSED, so it never reaches here).
                                io.AddKeyEvent(k, down);
                            }
                            break;

                        default:
                            break;
                        }
                    } else if (e->eventType == RE::INPUT_EVENT_TYPE::kMouseMove) {
                        // The engine gives DELTAS, not positions.
                        auto* m = static_cast<RE::MouseMoveEvent*>(e);
                        const float x = std::clamp(g_cursorX.load() + static_cast<float>(m->mouseInputX),
                                                   0.0f, io.DisplaySize.x);
                        const float y = std::clamp(g_cursorY.load() + static_cast<float>(m->mouseInputY),
                                                   0.0f, io.DisplaySize.y);
                        g_cursorX = x; g_cursorY = y;
                        io.AddMousePosEvent(x, y);
                    } else if (e->eventType == RE::INPUT_EVENT_TYPE::kThumbstick) {
                        auto* th = static_cast<RE::ThumbstickEvent*>(e);
                        if (th->IsLeft()) {
                            // EDGE-TRIGGERED into d-pad keys. ImGui's own nav repeat
                            // handles a held direction; passing the axis through
                            // would scroll continuously.
                            auto edge = [&](int i, bool on, ImGuiKey key) {
                                if (g_stickNav[i] != on) { g_stickNav[i] = on; io.AddKeyEvent(key, on); }
                            };
                            edge(0, th->yValue >  0.5f, ImGuiKey_GamepadDpadUp);
                            edge(1, th->yValue < -0.5f, ImGuiKey_GamepadDpadDown);
                            edge(2, th->xValue < -0.5f, ImGuiKey_GamepadDpadLeft);
                            edge(3, th->xValue >  0.5f, ImGuiKey_GamepadDpadRight);
                        }
                    }
                }

                // Board is open: TAKE the batch.
                // On the trampoline path the caller nulls the head pointer here and
                // the game sees nothing at all -- no vanilla menu bleed-through, no
                // Favorites on d-pad up, no control-flag churn.
                // On the sink path the game still RECEIVES these events (a sink
                // cannot null the array) and only SyncControlBlock's disabled
                // control categories make them inert.
                return true;
            }

            // The sink carrier. It cannot consume, so the Feed() verdict is
            // dropped here on purpose and SyncControlBlock does the consuming.
            RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events,
                                                  RE::BSTEventSource<RE::InputEvent*>*) override {
                static_cast<void>(Feed(a_events));
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // ── input carrier #1: the v1.1.4 call-site trampoline (1.6.1170/1.5.97) ──
        // Installed ONLY by InstallInputHook(), and only where the +0x7B byte
        // offset inside BSInputDeviceManager::PollInputDevices is verified. The
        // call it replaces is the one that dispatches the polled batch to every
        // registered sink, so nulling the caller's head pointer FIRST is what
        // makes the swallow total -- the engine's own PlayerControls /
        // MenuControls sinks never see the events, which is the only thing that
        // has ever actually stopped Favorites (d-pad up) opening over the board.
        //
        // NULL THE CALLER'S OWN HEAD POINTER, exactly as v1.1.4 (and MEO) do --
        // handing the engine a stack-local instead leaves the caller's list
        // intact and changes what a chained hook at the same site observes.
        struct InputDispatchHook {
            static void thunk(RE::BSTEventSource<RE::InputEvent*>* a_source, RE::InputEvent** a_events) {
                if (a_events && InputSink::Feed(a_events)) *a_events = nullptr;
                func(a_source, a_events);
            }
            static inline REL::Relocation<decltype(thunk)> func;
        };

        // Returns false WITHOUT patching unless the site still holds a whole E8
        // rel32 call (review-debt fix of 49c9d1b, 2026-10-01). The generator checks
        // the E8 offline and SeatVerified checks the function base, but neither sees
        // another plugin that patched this exact site first; write_call decodes the
        // rel32 without checking the opcode, so a foreign jmp/byte there would make
        // T::func garbage and crash on the first input poll. Only E8 is accepted: an
        // E9 (jmp) has different control flow and must not be turned into a call.
        template <class T>
        bool WriteThunkCall(REL::RelocationID a_id, REL::VariantOffset a_off) {
            const REL::Relocation<std::uintptr_t> hook{ a_id, a_off };
            const auto op = *reinterpret_cast<const std::uint8_t*>(hook.address());
            if (op != 0xE8) {
                spdlog::error("[overlay-probe] input call site {:X} holds opcode {:02X}, not E8 (another plugin "
                              "patched it?) -- trampoline NOT installed",
                              hook.address(), op);
                return false;
            }
            auto& trampoline = SKSE::GetTrampoline();
            T::func = trampoline.write_call<5>(hook.address(), T::thunk);
            return true;
        }

    }

    bool IsAvailable() { return g_ready.load(); }
    bool IsOpen()      { return g_open.load(); }
    void ClearPendingEdits() { std::scoped_lock lk(g_editMx); g_edits.clear(); }

    void ToggleHud() {
        const bool now = !g_hud.load();
        g_hud.store(now);
        spdlog::info("[board] HUD {}", now ? "on" : "off");
    }
    void SetHud(bool a_on) { g_hud.store(a_on); }

    void Toggle() {
        if (!g_ready.load()) return;
        const bool now = !g_open.load();
        if (now) {
            for (bool& s : g_stickNav) s = false;   // no stuck direction from last time
            g_shoutDownSeen = false;                // the opening press's RELEASE must not close it
            g_boardKeyDownSeen = false;             // same for iBoardKey
            g_justOpened = true;                    // R1 party-switch waits for a release after open
            g_cursorInit = true;                    // seed the cursor or the first click misses
            g_cursorX = g_bbW * 0.5f;
            g_cursorY = g_bbH * 0.5f;
        }
        if (now) g_open.store(true);
        else     CloseBoard();   // grace-swallow the release so it can't leak (Tween menu)
        spdlog::info("[board] {}", now ? "opened" : "closed");
    }

    // Copy a live rule table into flat views for the render thread.
    static void FillRuleViews(std::vector<RuleView>& a_out,
                              const std::vector<Gambit>& a_rules) {
        a_out.clear();
        a_out.reserve(a_rules.size());
        for (const auto& g : a_rules) {
            RuleView v;
            v.uid = g.uid;
            v.condOp = g.conditionOpcode; v.actOp = g.actionOpcode;
            v.param  = g.conditionParam;  v.spell = g.actionParamForm;
            v.enabled = g.enabled;        v.lastFired = g.lastFired; v.fail = g.lastFailReason;
            v.cooldownTenths = g.cooldownTenths;   // card G9
            v.firedAt = g.lastFiredAt;    // flair #9: the row pulse ages this
            if (v.spell) {
                if (auto* sp = RE::TESForm::LookupByID(v.spell))
                    v.spellName = sp->GetName() ? sp->GetName() : "?";
            }
            // #68: the cast-target subject, resolved to a display name here
            // (main thread) so the draw call never touches an engine pointer.
            v.subject = g.subjectSelector;
            v.subjectActorForm = g.subjectActorForm;
            if (g.actionOpcode == Vocab::kActCastTarget && v.spell)
                if (auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(v.spell))
                {
                    v.natureUndeclared = MFO::Actuation::SpellNatureUndeclared(sp);
                    v.selfDeliveredBuff = MFO::Actuation::SelfDeliveredBuff(sp);
                }
            if (v.subjectActorForm) {
                RE::Actor* act = nullptr;
                if (auto* f = RE::TESForm::LookupByID(v.subjectActorForm)) act = f->As<RE::Actor>();
                v.subjectName = act ? (act->GetName() ? act->GetName() : "?") : Str::Get(Str::K::Gb_SubjGone);
            } else {
                switch (static_cast<Vocab::Subject>(v.subject)) {
                case Vocab::Subject::Player:
                    if (auto* pc = RE::PlayerCharacter::GetSingleton())
                        v.subjectName = pc->GetName() ? pc->GetName() : Str::Get(Str::K::Gb_SubjPlayer);
                    break;
                case Vocab::Subject::NearestAlly: v.subjectName = Str::Get(Str::K::Gb_SubjAlly); break;
                case Vocab::Subject::Enemy:       v.subjectName = Str::Get(Str::K::Gb_SubjEnemy); break;
                case Vocab::Subject::Caster:      v.subjectName = Str::Get(Str::K::Gb_SubjSelf); break;
                case Vocab::Subject::Self:
                default:
                    v.subjectName = Str::Get(Str::K::Gb_SubjAuto);   // #68: subject 0 = Auto ladder, not self
                    // AUTO never casts a spell whose record does not say who it is for (cast/Auto.cpp,
                    // Fire, logistics): the saved Auto stays, inert and labelled.
                    if (v.natureUndeclared) v.subjectName = Str::Get(Str::K::Gb_SubjAutoUndeclared);
                    break;   // #68: subject 0 = Auto ladder, not self
                }
            }
            a_out.push_back(std::move(v));
        }
    }

    // Apply queued edits. MAIN THREAD ONLY (called from PublishSnapshot).
    // Give every rule a uid (main thread). Covers seeds, co-save loads and
    // adds -- the board resolves edits by uid, so an unassigned rule must never
    // reach the snapshot.
    void EnsureRuleUIDs() {
        for (auto& [fid, st] : g_followers)
            for (auto& tab : st.tables)
                for (auto& g : tab)
                    if (g.uid == 0) g.uid = NextRuleUID();
    }

    namespace {
        // #4: teach the spell (AddSpell) and CONSUME one spellbook from the player. Runs where every board edit runs -- the same
        // task the evaluator drains, so RemoveItem is the blessed worker-safe inventory path (§0.32) and AddSpell is the same
        // mutation class as the equips already issued here. GUARD against a stale snapshot: teach ONLY if the follower still lacks
        // the spell AND the player still carries the book, so a double-queued edit never eats a second book or grants a free spell
        // after the book was consumed/sold. Returns true when the follower KNOWS the spell afterwards (taught now, or already
        // known: then no book is consumed); false = book gone AND spell unknown (the caller sets nothing).
        // Shared by the gambit picker (a row) and the Classes tab's Teach Spells page (batch I item 7, no row).
        // NOT YET (INVARIANTS #84): the player's pack is read on demand (a source slot, Diagnostics.cpp SnapshotsBeginTick), so off the
        // main thread its first ask can be "not yet". Then nothing is taught or consumed, the edit is queued again for the next drain
        // (the ask has requested the snapshot) and it is said: a teach is never dropped silently (review F2/F4 of 35a8a778).
        // ON THE MAIN THREAD (INVARIANTS #83): AddSpell on the follower and RemoveItem on the PLAYER's pack are engine writes, and
        // the board's edit drain runs in the worker tick. So the worker only JUDGES here (he lacks the spell, the snapshot shows
        // the book) and POSTS the teach with FormIDs. On the main thread it is re-checked against the live pack (a double click
        // or a sold book never eats a second book or grants a free spell), run, logged, and the SAME edit is queued again: the
        // next drain finds the spell known and assigns it to the row (the path "already learned" always took). Posted = the row
        // waits one drain, exactly like NotYet. A teach that fails on main is said and queues nothing.
        enum class Teach { Known, Failed, NotYet, Posted };
        Teach TeachSpellNow(const EditCmd& c) {
            auto* follower = c.fid ? RE::TESForm::LookupByID<RE::Actor>(c.fid) : nullptr;
            auto* spell    = c.spell ? RE::TESForm::LookupByID<RE::SpellItem>(c.spell) : nullptr;
            auto* book     = c.book ? RE::TESForm::LookupByID<RE::TESBoundObject>(c.book) : nullptr;
            auto* pc       = RE::PlayerCharacter::GetSingleton();
            if (!follower || !spell) return Teach::Failed;
            if (follower->HasSpell(spell)) return Teach::Known;   // already learned (a prior edit taught it): never consume a second book
            if (!pc || !book) return Teach::Failed;
            const auto inv = InvSnap::Items(pc);
            if (!inv) {
                QueueEdit(c);
                spdlog::info("[board] teach {:08X} spell {:08X} (book {:08X}) waits: the player's inventory snapshot is not readable yet "
                             "(built on the main thread, INVARIANTS #84); queued again for the next board drain", c.fid, c.spell, c.book);
                return Teach::NotYet;
            }
            bool hasBook = false;
            for (auto& [o, d] : inv)
                if (o == book && d.first > 0) { hasBook = true; break; }
            if (!hasBook) return Teach::Failed;
            const auto teachOnMain = [](const EditCmd& a_c) -> bool {
                auto* f  = a_c.fid ? RE::TESForm::LookupByID<RE::Actor>(a_c.fid) : nullptr;
                auto* sp = a_c.spell ? RE::TESForm::LookupByID<RE::SpellItem>(a_c.spell) : nullptr;
                auto* bk = a_c.book ? RE::TESForm::LookupByID<RE::TESBoundObject>(a_c.book) : nullptr;
                auto* p  = RE::PlayerCharacter::GetSingleton();
                if (!f || !sp || !bk || !p) {
                    spdlog::warn("[board] teach {:08X} spell {:08X} (book {:08X}) NOT run on the main thread: the follower, spell or book no "
                                 "longer resolves (nothing taught, no book consumed)", a_c.fid, a_c.spell, a_c.book);
                    return false;
                }
                if (f->HasSpell(sp)) return true;   // taught in between (a double click): no second book
                if (EngineOps::LiveCountOnMain(p, bk) <= 0) {
                    spdlog::warn("[board] teach {:08X} spell {:08X} NOT run on the main thread: the player no longer carries book {:08X} "
                                 "(nothing taught)", a_c.fid, a_c.spell, a_c.book);
                    return false;
                }
                MainThread::NoteEngineWrite("Board::TeachSpellNow");
                f->AddSpell(sp);
                p->RemoveItem(bk, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                InvSnap::RebuildOnMain(p);   // the player's pack is a source slot: replace it in place, behind this write
                spdlog::info("[board] taught {:08X} spell {:08X}, consumed book {:08X}", a_c.fid, a_c.spell, a_c.book);
                return f->HasSpell(sp);
            };
            if (MainThread::EngineWritesAllowed())   // the main thread, or no pump installed (the legacy path): at once, as before
                return teachOnMain(c) ? Teach::Known : Teach::Failed;
            MainThread::Post([c, teachOnMain]() {
                if (teachOnMain(c)) QueueEdit(c);   // known now: the next drain assigns it to the row (uid 0, the Classes page: a no-op)
            });
            return Teach::Posted;
        }
    }

    void ApplyEdits() {
        std::vector<EditCmd> todo;
        { std::scoped_lock lk(g_editMx); todo.swap(g_edits); }
        if (todo.empty()) return;
        for (const auto& c : todo) {
            // #74 component 3: progression verbs. These mutate the ENGINE
            // (AddPerk / SetBaseActorValue / rapport) and g_prog is main-
            // thread-only (the poll's thread) — so they ride MainThread::Post
            // exactly like the harness hotkey, never this drain. The
            // allocator re-validates everything at apply time (§5's backend
            // gate): a stale board can only be REFUSED, never over-allocate.
            // Republish the views right after so the tab echoes on the next
            // snapshot instead of waiting out the poll cadence.
            // v1.1 Phase 6c: the generic add-on-action carrier. EditKind names
            // only AddonAction; the specific verb rides c.verbId (AddonVerb).
            // The verb→backend dispatch below stays progression-shaped (Phase
            // 7/9 routes it through the manifest).
            if (c.kind == EditKind::AddonAction) {
                const int   verb  = c.verbId;
                const auto  fid   = c.fid;
                const auto  perk  = c.perk;   // §18.6: SetClass carries the class-def id here
                const float param = c.param;
                // Capture the revert/reload generation at POST time. If a revert
                // (ClearAll) or reload (OnPostLoad) bumps it before this closure
                // runs, MainThread::Clear was meant to drop us — but if the queue
                // raced the Clear, bail here so a stale edit can't land on the
                // NEXT save's same-FormID actor.
                const int gen = ProgAllocator::PollGeneration();
                MainThread::Post([verb, fid, perk, param, gen]() {
                    if (ProgAllocator::PollGeneration() != gen) {
                        spdlog::info("[prog] board edit dropped: superseded by revert/reload "
                                     "(actor {:08X})", fid);
                        return;
                    }
                    auto* actor = RE::TESForm::LookupByID<RE::Actor>(fid);
                    if (!actor) {
                        spdlog::info("[prog] board edit dropped: actor {:08X} unresolvable", fid);
                        return;
                    }
                    // item 2b: SetClass/Respec below reach Followers::TryEnsureRecord
                    // on THIS main thread. That is only safe because a board-
                    // addressable follower already has a g_followers record (so
                    // TryEnsureRecord finds, never inserts). This scope arms the
                    // tripwire that logs a HAZARD if any of them ever inserts.
                    Followers::BoardEditScope boardEditGuard;
                    switch (static_cast<AddonVerb>(verb)) {
                    case AddonVerb::SetClass:
                        // The §15 onboarding as ONE player action: enroll on
                        // first contact (refuses with a named line when
                        // already enrolled), then the class pick auto-scales.
                        // §18.6: perk holds the declared class-def FormID.
                        if (auto it2 = ProgAllocator::g_prog.find(fid);
                            it2 == ProgAllocator::g_prog.end() || !it2->second.enrolled)
                            ProgAllocator::Enroll(actor);
                        ProgAllocator::SetClass(actor, perk);
                        break;
                    case AddonVerb::AllocPerk:
                        ProgAllocator::AllocatePerk(actor, perk);
                        break;
                    case AddonVerb::Respec:
                        ProgAllocator::Respec(actor);
                        break;
                    case AddonVerb::SetManual:   // #74 §16
                        ProgAllocator::SetManualSkills(actor, param > 0.5f);
                        break;
                    case AddonVerb::ApplySkillPoint:   // #74 §16 — param = AV ordinal
                        ProgAllocator::ApplyManualSkillPoint(actor,
                            static_cast<RE::ActorValue>(static_cast<int>(param + 0.5f)));
                        break;
                    default:
                        break;
                    }
                    ProgAllocator::PublishBoardViews();
                });
                continue;
            }

            // 86e3eewaf: remove from roster. A per-FOLLOWER edit (uid/table unused). This
            // drain is the worker that owns g_followers; Followers::RequestRosterRemoval
            // re-validates (record, not following, not in flight) and runs the three-hop
            // release -> main-thread undo -> worker erase (contract in Followers.h).
            if (c.kind == EditKind::RemoveFromRoster) {
                Followers::RequestRosterRemoval(c.fid);
                continue;
            }

            auto it = g_followers.find(c.fid);
            if (it == g_followers.end()) continue;
            // Class card C10: equip / classes off / reset. This drain is the worker that owns g_followers, which is what the
            // worker-only Classes::EquipClass family needs (Board_Classes.cpp).
            if (c.kind == EditKind::ClassAction) { ApplyClassEdit(c, it->second); continue; }
            const int table = std::clamp(c.table, 0, 1);
            auto& tab = it->second.tables[table];

            if (c.kind == EditKind::Add) {
                // Re-check the slot cap on the MAIN thread -- the draw's gate
                // read a stale snapshot, so two Adds in one window could both
                // pass it and overflow the rank's slots (silently truncated at
                // next load, #11).
                const int slots = SlotsForRank(it->second.rank, static_cast<Table>(table));
                if ((int)tab.size() < slots) {
                    Gambit g; g.uid = NextRuleUID();
                    // Default to a rule that is VALID in this table's vocabulary
                    // -- a logistics rule seeded with the combat-only kActWait
                    // would show a raw opcode and cycle from nowhere.
                    g.conditionOpcode = Vocab::kCondAlways;
                    g.actionOpcode = (table == 1) ? Vocab::kActLootEquipment : Vocab::kActWait;
                    tab.push_back(g);
                }
                continue;
            }

            // #65: a per-FOLLOWER edit, not per-gambit -- keyed on c.fid alone
            // (uid/table are unused, same "no per-rule identity" shape as Add
            // above). Absolute pick by index, same c.param convention as
            // SetCond/SetAct; clamp so a stray value never writes an
            // out-of-range stance ordinal into the co-save.
            if (c.kind == EditKind::SetClassOverride) {
                it->second.combatClassOverride =
                    static_cast<std::uint8_t>(std::clamp((int)(c.param + 0.5f), 0, 3));
                // The resolved-class mirror the base HMS split reads (#74) sees the
                // new pick at once, not at the next Refresh. Worker domain, g_mx leaf.
                Followers::RepublishActiveMirror();
                continue;
            }

            // T#78: the per-follower MFO master switch. A per-FOLLOWER edit like
            // SetClassOverride above (uid/table unused, keyed on c.fid). This
            // ONLY flips the bool. ApplyEdits drains on the SAME task worker that
            // owns g_followers and runs Scheduler::Tick (MAP: the Board.h
            // "MAIN THREAD ONLY" header is corrected), so this write and the
            // tick's read are same-thread, lock-free (#4) -- identical to how the
            // combat stance is written here and read on the tick. The release-on-
            // disable is deliberately NOT done here: it runs on the OFF edge in
            // Scheduler's per-follower tick, sharing the exact helper + worker as
            // the dismissal sweep (Followers::ReleaseHeldState).
            if (c.kind == EditKind::SetMfoEnabled) {
                it->second.mfoEnabled = (c.param > 0.5f);
                Followers::RepublishActiveMirror();   // MFO-B12: worker-domain, g_mx is a leaf
                continue;
            }

            // 86e3phy41: the per-follower "Wear helmets" override. A per-FOLLOWER edit like the two
            // above (uid/table unused, keyed on c.fid), same worker as the tick's reads (#4). Absolute
            // pick by index, clamped to [0,2] so a stray value never reaches the co-save byte. The
            // loot / buy / declaration paths read it on their next pass; nothing is released here.
            if (c.kind == EditKind::SetHelmetOverride) {
                it->second.helmetOverride = static_cast<std::uint8_t>(std::clamp((int)(c.param + 0.5f), 0, 2));
                continue;
            }

            // IAUS card I7: the per-follower "IAUS combat" switch (FLWR bit 3). A per-FOLLOWER edit keyed on c.fid like
            // the two above, applied here on the ApplyEdits worker that owns g_followers (#4). It ONLY flips the bool:
            // the toggle EDGE (stand the running decision down, either direction) is detected by the scan itself
            // (Scheduler::IausToggleEdge, worker), so nothing from the old source survives (design 1.3).
            if (c.kind == EditKind::SetIausCombat) {
                it->second.iausCombat = (c.param > 0.5f);
                continue;
            }

            // batch I item 7: the Classes tab's Teach Spells page. A per-FOLLOWER teach with no gambit row (uid 0): the same
            // guarded AddSpell + book consume as the picker's TeachSpell below, and nothing is assigned to a rule.
            if (c.kind == EditKind::TeachSpell && c.uid == 0) {
                TeachSpellNow(c);
                continue;
            }

            // Resolve by IDENTITY, not index (#31). A command whose rule is
            // gone -- deleted, reseeded -- is dropped, never misapplied.
            int i = -1;
            for (int k = 0; k < (int)tab.size(); ++k) if (tab[k].uid == c.uid) { i = k; break; }
            if (i < 0) continue;

            switch (c.kind) {
            case EditKind::Del:    tab.erase(tab.begin()+i); break;
            case EditKind::MoveUp: if (i > 0) std::swap(tab[i], tab[i-1]); break;
            case EditKind::MoveDown: if (i+1 < (int)tab.size()) std::swap(tab[i], tab[i+1]); break;
            case EditKind::Toggle: tab[i].enabled = !tab[i].enabled; break;
            case EditKind::CycleCond: {
                // Cycle within THIS table's vocabulary, so logistics rules reach
                // logistics conditions and combat rules reach combat ones.
                const VocabEntry* t = (table == 1) ? kCondsLogi : kCondsCombat;
                const int tn = (table == 1) ? (int)std::size(kCondsLogi)
                                            : (int)std::size(kCondsCombat);
                int n = cycleIdx(tab[i].conditionOpcode, t, tn, (int)c.param);
                tab[i].conditionOpcode = t[n].op; break; }
            case EditKind::CycleAct: {
                const VocabEntry* t = (table == 1) ? kActsLogi : kActsCombat;
                const int tn = (table == 1) ? (int)std::size(kActsLogi)
                                            : (int)std::size(kActsCombat);
                int n = cycleIdx(tab[i].actionOpcode, t, tn, (int)c.param);
                const std::string prevOp = tab[i].actionOpcode;
                tab[i].actionOpcode = t[n].op;
                // card G9: no hidden pacing; a new Block row starts at 4 s (review F2 of 88777f7)
                tab[i].cooldownTenths = CooldownAfterActionChange(prevOp, tab[i].actionOpcode, tab[i].cooldownTenths);
                break; }
            case EditKind::SetParam: tab[i].conditionParam = c.param; break;
            case EditKind::SetSpell: tab[i].actionParamForm = c.spell; break;
            case EditKind::TeachSpell: {
                // #4: teach the spell and CONSUME one spellbook (TeachSpellNow), then set it as the gambit's spell.
                if (TeachSpellNow(c) == Teach::Known) tab[i].actionParamForm = c.spell;   // NotYet / Posted: queued again, the row waits
                break;
            }
            case EditKind::SetCond: {
                // Absolute pick by index into THIS table's condition vocabulary
                // (writes the frozen opcode string, exactly as CycleCond does).
                const VocabEntry* t = (table == 1) ? kCondsLogi : kCondsCombat;
                const int tn = (table == 1) ? (int)std::size(kCondsLogi)
                                            : (int)std::size(kCondsCombat);
                const int n = std::clamp((int)(c.param + 0.5f), 0, tn - 1);
                // When the ParamKind changes (e.g. Percent -> Count), the old
                // param is meaningless in the new kind — a stale 0.5 left on a
                // Count condition reads as silently always/never-true. Snap it to
                // the new kind's default.
                const ParamKind oldKind = kindFor(tab[i].conditionOpcode, t, tn);
                const ParamKind newKind = t[n].kind;
                tab[i].conditionOpcode = t[n].op;
                if (oldKind != newKind) {
                    switch (newKind) {
                    case ParamKind::Percent:  tab[i].conditionParam = 0.5f;   break;
                    case ParamKind::Count:    tab[i].conditionParam = 5.0f;   break;
                    case ParamKind::Distance: tab[i].conditionParam = 500.0f; break;
                    case ParamKind::None:
                    default:                  tab[i].conditionParam = 0.0f;   break;
                    }
                }
                break; }
            case EditKind::SetAct: {
                const VocabEntry* t = (table == 1) ? kActsLogi : kActsCombat;
                const int tn = (table == 1) ? (int)std::size(kActsLogi)
                                            : (int)std::size(kActsCombat);
                const int n = std::clamp((int)(c.param + 0.5f), 0, tn - 1);
                const std::string prevOp = tab[i].actionOpcode;
                tab[i].actionOpcode = t[n].op;
                // Card G9: a row moved off a cooldown-exposed action loses its cooldown, so it is never paced by
                // a value its row no longer shows (marth Q7: only power-attack rows show it). A new Block row
                // starts at 4 s (review F2 of 88777f7).
                tab[i].cooldownTenths = CooldownAfterActionChange(prevOp, tab[i].actionOpcode, tab[i].cooldownTenths);
                break; }
            // #68: absolute picks from the target popup, same shape as
            // SetCond/SetAct. Self/Player/NearestAlly CLEAR any stale
            // specific-follower pick; a specific follower gets the sentinel
            // subjectSelector so a later demotion (the actor goes away)
            // reads as Self, never a leftover Player/NearestAlly nobody chose.
            case EditKind::SetSubject:
                tab[i].subjectSelector   = static_cast<std::uint8_t>(c.param + 0.5f);
                tab[i].subjectActorForm  = 0;
                break;
            case EditKind::SetSubjectActor:
                tab[i].subjectActorForm = c.subjectActor;
                tab[i].subjectSelector  = kSubjectSpecificFollower;
                break;
            // Card G9: the cooldown list's pick, tenths of a second. Refused on a row whose action no longer shows
            // the cell (a stale snapshot: the action changed between the draw and this apply).
            case EditKind::SetCooldown:
                if (CooldownExposed(tab[i].actionOpcode))
                    tab[i].cooldownTenths = static_cast<std::uint16_t>(
                        std::clamp((int)(c.param + 0.5f), 0, (int)kMaxCooldownTenths));
                break;
            default: break;
            }
        }
    }

    // Spell picker grouping (main thread, snapshot build): school from the costliest effect's base
    // MGEF "Magic Skill" MEMBER (not the GetAssociatedSkill vfunc); effect key = archetype, then name.
    static int SpellSchoolRank(const RE::MagicItem* sp, std::string* effectKey) {
        const auto* eff  = sp ? sp->GetCostliestEffectItem() : nullptr;
        const auto* mgef = eff ? eff->baseEffect : nullptr;
        if (effectKey) {
            effectKey->clear();
            if (mgef) {
                const char* n = mgef->GetName();
                char buf[16];
                std::snprintf(buf, sizeof buf, "%03u|", static_cast<unsigned>(mgef->data.archetype));
                *effectKey = std::string(buf) + (n ? n : "");
            }
        }
        if (!mgef) return 5;
        switch (mgef->data.associatedSkill) {
        case RE::ActorValue::kAlteration:  return 0;
        case RE::ActorValue::kConjuration: return 1;
        case RE::ActorValue::kDestruction: return 2;
        case RE::ActorValue::kIllusion:    return 3;
        case RE::ActorValue::kRestoration: return 4;
        default:                           return 5;
        }
    }

    // R3 (town): where this follower is and what his errand is doing. Worker-side (PublishSnapshot), copies strings into the row so
    // the render thread never touches the actor. A named cell wins, else the location name. withYou = same parent cell as the player.
    // Errand::Describe copies under the errand table mutexes and reads no engine object.
    static void FillTownInfo(FollowerRow& a_row, RE::Actor* a_actor, RE::PlayerCharacter* a_player) {
        if (!a_actor) return;
        auto* c = a_actor->GetParentCell();
        a_row.withYou = c && a_player && c == a_player->GetParentCell();
        if (!a_row.withYou) {
            if (c && c->GetName() && *c->GetName())                                          a_row.location = c->GetName();
            else if (auto* loc = a_actor->GetCurrentLocation(); loc && loc->GetName() && *loc->GetName()) a_row.location = loc->GetName();
        }
        a_row.errand = Logistics::Errand::Describe(a_row.id);
    }

    void PublishSnapshot() {
        ApplyEdits();       // main-thread: fold in whatever the editor queued
        EnsureRuleUIDs();   // every rule has a stable id before it is snapshotted
        Snapshot s;
        s.frame = g_frame.fetch_add(1);

        s.combatEvents = Rapport::CombatEventCount();
        s.minutes      = Rapport::SessionMinutes();
        s.kills        = Rapport::SessionKills();
        s.rapport      = Rapport::SessionRapport();
        s.evalTicks    = Scheduler::TicksThisSession();
        s.evalMs       = Scheduler::LastTickMs();

        s.rate         = Config::g_rapportRate.load();
        s.killVal      = Config::g_rapportKill.load();
        s.bossMult     = Config::g_rapportBossMult.load();
        s.dragonMult   = Config::g_rapportDragonMult.load();
        s.radius       = Config::g_sharedRadius.load();
        s.allowSummons = Config::g_allowSummons.load();
        s.rank2 = Config::g_rank2.load(); s.rank3 = Config::g_rank3.load();
        s.rank4 = Config::g_rank4.load(); s.rank5 = Config::g_rank5.load();
        {
            const auto lk = Rapport::GetLastKill();
            s.lastKillName    = lk.name;
            s.lastKillKind    = lk.kind;
            s.lastVictimLevel = lk.victimLevel;
            s.lastPlayerLevel = lk.playerLevel;
            s.lastAwarded     = lk.awarded;
            s.lastCredited    = lk.credited;
            s.lastValid       = lk.valid;
        }
        s.bossLevelDelta = Config::g_bossLevelDelta.load();
        s.quirksActive   = Followers::QuirksActive();
        s.quirksInactive = Followers::QuirksInactive();
        // #74 / 6b component 3: the GENERIC hosted board-tab list (refcount copy
        // of the allocator's published views, one envelope per declared add-on
        // tab; built on the MAIN thread — this drain runs on the task worker, so
        // it must never read g_prog itself, only the immutable snap).
        s.boardTabs = ProgAllocator::CopyBoardTabViews();

        auto* player = RE::PlayerCharacter::GetSingleton();

        // Active followers first, with live vitals.
        //
        // THREADING (#4 + Wave-1): this drain runs on the serial TASK WORKER —
        // the same domain that owns g_active/g_followers and runs Scheduler::Tick
        // and Followers::Refresh — so the roster reads here do not race those.
        // The one cross-thread writer that CAN touch state mid-drain is a Board
        // Prog edit (SetClass/Respec) that rides MainThread::Post; item 2b proves
        // that path never INSERTS into g_followers for a rostered follower. For
        // defence-in-depth we still walk the Wave-1 any-thread FormID mirror
        // (Followers::ActiveSnapshot) instead of the raw g_active handle vector,
        // matching the discipline every other off-serial reader now follows.
        auto activeIds = Followers::ActiveSnapshot();
        const bool inTown = Config::g_townErrands.load() && Logistics::Errand::PlayerInTown();   // follower gold shows only in a town
        // Town mode (ClickUp 1dfcuabc4dr): a follower who is AWAY (off the roster with a town errand running) is built through this SAME loop so his gambit editor is complete. He is not
        // active: no vitals, gold, glyphs, distance or taunt gate, and no inventory / 3D read (the loop below reads none of
        // those for him). What it does read is MFO's own record and the actor's spell list / actor values.
        std::vector<RE::FormID> loopIds(activeIds->begin(), activeIds->end());
        const std::size_t activeCount = loopIds.size();
        std::unordered_set<RE::FormID> awaySet;
        for (const auto& [id, st] : g_followers) {
            if (Followers::IsTrackedFast(id)) continue;
            auto* af = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!af) continue;
            if (!Logistics::Errand::Describe(id).empty()) {   // away = out on a town errand only (marth); a waiting / dismissed one stays a retained row
                loopIds.push_back(id);
                awaySet.insert(id);
            }
        }
        for (std::size_t li = 0; li < loopIds.size(); ++li) {
            const RE::FormID fid = loopIds[li];
            const bool isActive = li < activeCount;
            auto* a = RE::TESForm::LookupByID<RE::Actor>(fid);
            if (!a) continue;
            FollowerRow r;
            r.id        = a->GetFormID();
            r.name      = a->GetName() ? a->GetName() : "?";   // null-guard like every sibling
            r.active    = isActive;
            FillTownInfo(r, a, player);
            if (!isActive) {
                r.away = true;
                r.stillFollower = Followers::IsEligibleFollower(a);
                if (auto* c = a->GetParentCell(); c && c->GetName() && *c->GetName()) r.cell = c->GetName();
                else if (auto* loc = a->GetCurrentLocation(); loc && loc->GetName() && *loc->GetName()) r.cell = loc->GetName();
            }
            if (isActive && inTown) r.gold = Logistics::Errand::Rest::FollowerGold(a);   // worker read; the render thread sees only the int
            r.meleeInRight = Taunt::MeleeInRightHand(a);   // the picker offers act.taunt only while true (null process = false, safe unloaded)
            if (isActive) {
            r.teammate  = a->IsPlayerTeammate();
            r.commanded = a->IsCommandedActor();
            r.inCombat  = APMFBridge::InCombat(a);   // the HUD's combat glyph: a Harbinger substrate is not combat (v26)
            // Activity glyphs (worker-domain reads; this drain IS the worker, #4).
            // r.looting reads JustLooted, NOT IsLooting: IsLooting is a travel-
            // slot proxy (true the whole walk-there, even on an arrival that
            // finds nothing; false for arm's-reach loot that never claims a
            // slot at all) -- neither necessary nor sufficient for a real
            // pickup. JustLooted stamps only at a confirmed acquisition.
            // WalkingLootLeg adds the walk itself, but only once the engine is
            // really running the travel package (not merely dispatched).
            r.looting   = Logistics::JustLooted(r.id) || Logistics::WalkingLootLeg(a);
            r.trading   = Logistics::IsTrading(r.id);
            // Town run 6 (marth): on a town errand (physical or off-screen) the Looting and Trading slots both light.
            if (Logistics::Errand::Active(r.id)) { r.looting = true; r.trading = true; }

            // ONE formula, shared with the evaluator. These bars are how the
            // player checks why a rule did or did not fire, so a HUD that
            // computed HP% differently from the thing deciding would make the
            // Field Kit lie at exactly the moment it is consulted.
            r.healthPct  = Vocab::HealthPct(a);
            r.magickaPct = Vocab::MagickaPct(a);
            r.staminaPct = Vocab::StaminaPct(a);
            // Raw H/M/S current+max for the Followers-tab readout (SAME reads as the
            // pct bars; precomputed here on main so the render thread reads floats).
            r.healthCur  = Vocab::VitalCur(a, RE::ActorValue::kHealth);
            r.healthMax  = Vocab::VitalMax(a, RE::ActorValue::kHealth);
            r.magickaCur = Vocab::VitalCur(a, RE::ActorValue::kMagicka);
            r.magickaMax = Vocab::VitalMax(a, RE::ActorValue::kMagicka);
            r.staminaCur = Vocab::VitalCur(a, RE::ActorValue::kStamina);
            r.staminaMax = Vocab::VitalMax(a, RE::ActorValue::kStamina);
            if (player) {
                r.distance   = a->GetPosition().GetDistance(player->GetPosition());
                r.playerName = player->GetName() ? player->GetName() : Str::Get(Str::K::Gb_SubjPlayer);
            }
            }
            if (player && !isActive) r.playerName = player->GetName() ? player->GetName() : Str::Get(Str::K::Gb_SubjPlayer);
            // #68: the cast-target picker's follower list -- every OTHER
            // active teammate by name (never this row's own actor). Same
            // roster ActiveSnapshot feeds the outer loop.
            for (RE::FormID aid : *activeIds) {
                if (aid == fid) continue;
                auto* ally = RE::TESForm::LookupByID<RE::Actor>(aid);
                if (!ally) continue;
                r.alliesForPicker.emplace_back(ally->GetFormID(),
                                               ally->GetName() ? ally->GetName() : "?");
            }

            if (auto it = g_followers.find(r.id); it != g_followers.end()) {
                r.rapport        = it->second.rapport;
                r.rank           = it->second.rank;
                r.combatClassOverride = it->second.combatClassOverride;
                r.mfoEnabled     = it->second.mfoEnabled;   // T#78
                r.helmetOverride = it->second.helmetOverride;   // 86e3phy41
                r.iausCombat     = it->second.iausCombat;       // IAUS card I7
                r.combatRules    = static_cast<std::uint8_t>(it->second.combat().size());
                r.logisticsRules = static_cast<std::uint8_t>(it->second.logistics().size());
                r.combatSlots    = SlotsForRank(it->second.rank, Table::Combat);
                r.logisticsSlots = SlotsForRank(it->second.rank, Table::Logistics);
                FillRuleViews(r.combat,    it->second.combat());
                FillRuleViews(r.logistics, it->second.logistics());
                // Spells an existing rule already names: a now-hidden (unsupported) spell stays in the
                // picker for such a rule, suffixed, so a saved choice never vanishes from view.
                std::unordered_set<RE::FormID> ruleSpells;
                for (const auto* rv : { &r.combat, &r.logistics })
                    for (const auto& v : *rv) if (v.spell) ruleSpells.insert(v.spell);
                // The follower's castable spells, for the board's picker. Same
                // VisitSpells pattern the seed uses. Precompute the tooltip metrics
                // HERE (main thread): CalculateMagickaCost is the ACTOR overload
                // (bakes in this follower's skill+perks -- the SAME number that gates
                // casting in Actuation) and the description is synthesized from the
                // spell's effects; both are cached so the render thread reads values.
                struct SpellList : RE::Actor::ForEachSpellVisitor {
                    std::vector<FollowerRow::SpellPick>* out;
                    RE::Actor*                           follower;
                    const std::unordered_set<RE::FormID>* inUse = nullptr;
                    RE::BSContainer::ForEachResult Visit(RE::SpellItem* sp) override {
                        if (sp && MFO::Vocab::IsCastableSpell(sp)) {
                            // Hide a spell MFO can only cast by the unanimated direct fallback (decided from
                            // the record alone). Picker only: AUTO and casting are untouched.
                            const char* why = nullptr;
                            bool unsupported = false;
                            if (MFO::Actuation::CastRoadUnsupported(sp, &why)) {
                                static std::unordered_set<RE::FormID> s_logged;   // once per session per spell
                                if (s_logged.insert(sp->GetFormID()).second)
                                    spdlog::info("[spell-support] hidden from picker: {} {:08X} -- {}",
                                                 sp->GetName() ? sp->GetName() : "?", sp->GetFormID(), why ? why : "?");
                                if (!inUse || !inUse->count(sp->GetFormID())) return RE::BSContainer::ForEachResult::kContinue;
                                unsupported = true;   // a rule already points at it: keep it, marked
                            }
                            FollowerRow::SpellPick p;
                            p.id          = sp->GetFormID();
                            p.name        = sp->GetName() ? sp->GetName() : "?";
                            if (unsupported) p.name += " (unsupported)";
                            if (MFO::Actuation::SpellNatureUndeclared(sp))
                                p.name = Str::Fmt(Str::K::Gb_SpellNatureHint, { p.name });   // not hidden: a hint
                            p.magickaCost = follower ? static_cast<int>(sp->CalculateMagickaCost(follower) + 0.5f) : 0;
                            p.tooltip     = Progression::SpellEffectsText(sp);
                            p.school      = SpellSchoolRank(sp, &p.effectKey);
                            out->push_back(std::move(p));
                        }
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                } vis; vis.out = &r.knownSpells; vis.follower = a; vis.inUse = &ruleSpells;
                a->VisitSpells(vis);
                std::stable_sort(r.knownSpells.begin(), r.knownSpells.end(),
                    [](const FollowerRow::SpellPick& x, const FollowerRow::SpellPick& y) {
                        if (x.school != y.school) return x.school < y.school;
                        if (x.effectKey != y.effectKey) return x.effectKey < y.effectKey;
                        if (x.name != y.name) return x.name < y.name;
                        return x.magickaCost < y.magickaCost;
                    });

                // #4: teachable spells -- books in the PLAYER's pack whose spell
                // this follower does not yet know. Offered in the picker as
                // "Name (spellbook)"; teaching consumes the book. Read-only here
                // (a snapshot); the actual AddSpell + book consume runs in
                // ApplyEdits on the main thread.
                // Only while the board is OPEN: the player's pack is an on-demand snapshot (INVARIANTS #84, review F2 of 35a8a778),
                // and the closed board's periodic publish would keep it wanted (rebuilt) forever. A not-yet read lists nothing; the
                // open board republishes every tick, so the list fills on the next publish or the one after.
                if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc && IsOpen()) {
                    const MFO::Iaus::ClassGate teachGate = MFO::Iaus::SpellBook::GateFor(a->GetFormID(), false);   // gating fields only, never the live class rows (TuningFile swaps them on the pump worker); once per row, not per tome
                    for (auto& [obj, data] : InvSnap::Items(pc)) {
                        if (!obj || data.first <= 0) continue;
                        auto* book = obj->As<RE::TESObjectBOOK>();
                        if (!book || !book->TeachesSpell()) continue;
                        auto* sp = book->data.teaches.spell;
                        if (!sp || !MFO::Vocab::IsCastableSpell(sp)) continue;
                        if (a->HasSpell(sp)) continue;   // already known -> not teachable
                        if (MFO::Actuation::CastRoadUnsupported(sp)) continue;   // hidden from the picker: not teachable through it either
                        FollowerRow::Teachable t{ sp->GetFormID(), book->GetFormID(),
                                                  sp->GetName() ? sp->GetName() : "?",
                                                  static_cast<int>(sp->CalculateMagickaCost(a) + 0.5f),
                                                  Progression::SpellEffectsText(sp) };
                        t.school = SpellSchoolRank(sp, &t.effectKey);
                        auto drop = MFO::Iaus::Prune::Drop::Keep;
                        t.iausWeighed = MFO::Iaus::SpellBook::WouldWeigh(sp, teachGate, nullptr, &drop);
                        t.iausSelfBlast = drop == MFO::Iaus::Prune::Drop::SelfBlast &&
                                          (!teachGate.resolved || teachGate.spellsOnClass || teachGate.spellsFromMastered);   // a class that casts no spell is not told about one
                        r.teachableSpells.push_back(std::move(t));
                    }
                    std::stable_sort(r.teachableSpells.begin(), r.teachableSpells.end(),
                        [](const FollowerRow::Teachable& x, const FollowerRow::Teachable& y) {
                            if (x.school != y.school) return x.school < y.school;
                            if (x.effectKey != y.effectKey) return x.effectKey < y.effectKey;
                            if (x.name != y.name) return x.name < y.name;
                            return x.magickaCost < y.magickaCost;
                        });
                }
            }
            r.combatSlots    = SlotsForRank(r.rank, Table::Combat);
            r.logisticsSlots = SlotsForRank(r.rank, Table::Logistics);
            s.rows.push_back(std::move(r));
        }

        // Then retained-but-inactive records, so dismissal is visibly
        // non-destructive rather than something you take on faith. This g_followers
        // iteration is worker-domain (see the threading note above); the only
        // rehash hazard is a MAIN-thread insert, which item 2b closes by proving
        // the Board Prog-edit path never inserts for a rostered follower. Active
        // membership goes through the Wave-1 any-thread mirror (IsTrackedFast).
        for (const auto& [id, st] : g_followers) {
            if (Followers::IsTrackedFast(id)) continue;
            if (awaySet.count(id)) continue;   // already built above with the full editor data
            FollowerRow r;
            r.id      = id;
            r.name    = std::format("{:08X}", id);
            if (auto* f = RE::TESForm::LookupByID(id)) {
                if (auto* a = f->As<RE::Actor>(); a && a->GetName() && *a->GetName()) {
                    r.name = a->GetName();
                }
                // Current cell name, else the location name (retained followers only). Worker-side
                // read-only lookups copied into the snapshot, so the render thread never touches the actor.
                if (auto* a = f->As<RE::Actor>()) {
                    r.stillFollower = Followers::IsEligibleFollower(a);   // 86e3eewaf F3: worker read, flags + AVs
                    if (auto* c = a->GetParentCell(); c && c->GetName() && *c->GetName()) {
                        r.cell = c->GetName();
                    } else if (auto* loc = a->GetCurrentLocation(); loc && loc->GetName() && *loc->GetName()) {
                        r.cell = loc->GetName();
                    }
                    FillTownInfo(r, a, player);
                }
            }
            r.active         = false;
            r.rapport        = st.rapport;
            r.rank           = st.rank;
            r.combatClassOverride = st.combatClassOverride;
            r.mfoEnabled     = st.mfoEnabled;   // T#78
            r.helmetOverride = st.helmetOverride;   // 86e3phy41
            r.iausCombat     = st.iausCombat;       // IAUS card I7
            r.combatRules    = static_cast<std::uint8_t>(st.combat().size());
            r.logisticsRules = static_cast<std::uint8_t>(st.logistics().size());
            r.combatSlots    = SlotsForRank(st.rank, Table::Combat);
            r.logisticsSlots = SlotsForRank(st.rank, Table::Logistics);
            s.rows.push_back(std::move(r));
        }

        {
            std::scoped_lock lk(g_snapMx);
            g_snapshot = std::move(s);
        }
    }

    // ── the input trampoline, installed at PLUGIN LOAD ──────────────────────
    // SEPARATE from Install() and called much earlier (plugin.cpp, straight
    // after SKSE::Init) for one reason: this patches five live bytes inside
    // BSInputDeviceManager::PollInputDevices, and that function runs on a
    // dedicated input thread. At plugin load that thread does not exist yet, so
    // the patch cannot race a thread executing the very instruction being
    // rewritten. v1.1.4 installed here for the same reason. The swapchain hooks
    // in Install() need the opposite (a LIVE renderer), which is why they stay
    // at kDataLoaded.
    //
    // VERSION GATE. Address Library resolves the FUNCTION BASE on every runtime
    // but not the byte offset of an instruction inside it, so `+0x7B` has to be
    // verified per runtime. 5c0957c removed this hook because on 1.5.x / 1.7.x
    // that offset was ASSUMED to land mid-instruction and write_call would then
    // corrupt the function. TWO runtimes are now VERIFIED, EACH AGAINST ITS OWN
    // DISASSEMBLED, STEAMSTUB-UNPACKED BINARY AND ITS OWN ADDRESS LIBRARY -- this
    // is a per-runtime path, not one construct assumed to span both (CLAUDE.md
    // principle 11). 1.7.x is still unverified and still takes the sink path.
    //
    // AE 1.6.1170 -- id 68617 -> RVA 0xCD8F40 (versionlib-1-6-1170-0.bin):
    //   0x140CD8F40 = PollInputDevices -- it loops four times over
    //     [rcx+0x60 + i*8] calling vfunc +0x10 on each non-null entry, which is
    //     BSInputDeviceManager::devices[4] (pinned BSInputDeviceManager.h:80)
    //     being Process()ed, and its call to 0x140CD4F70 (id 68542, the
    //     ControlMap user-event mapping pass) returns at +0x58 -- the exact
    //     callee and intra-function offset the 2026-09-08 crash log recorded.
    //   0x140CD8F40 + 0x7B = 0x140CD8FBB = `e8 40 0e 00 00`, a 5-byte E8 rel32
    //     CALL to 0x140CD9E00, entered with rcx = the manager (which IS the
    //     BSTEventSource) and rdx = &(a stack slot holding the batch head). So
    //     write_call<5> replaces a whole instruction, the thunk signature is
    //     right, and `*a_events = nullptr` writes the CALLER'S STACK SLOT, not
    //     an engine global -- the swallow is scoped to this one dispatch.
    //
    // SE 1.5.97 -- id 67315 -> RVA 0xC150B0 (version-1-5-97-0.bin, format 1;
    //   the decoder was validated first on the AE pair 68545 -> 0xCD5650 and
    //   68542 -> 0xCD4F70, and on the SE pair 67245 -> 0xC11C60 that the
    //   ToggleControls note below already carries):
    //   0x140C150B0 = PollInputDevices. Its body is instruction-for-instruction
    //     the same function as AE's -- identical mnemonics at identical
    //     intra-function offsets from +0x0 to the +0xC8 ret, differing only in
    //     rel32 displacements and rip-relative globals. Its four calls sit at
    //     the SAME offsets: +0x53 -> 0x140C11600, +0x5B -> 0x140C10860,
    //     +0x7B -> 0x140C15E00, +0x87 -> 0x140C16C80. Two of those four are
    //     named outright in the pinned CommonLibSSE-NG source comment
    //     (BSInputDeviceManager.cpp:147-150, written against SE):
    //     "ControlMap::sub_140C11600(InputEvent*)" and
    //     "Rumble::Update_140C10860(float secsSinceLastFrame)". That is an
    //     INDEPENDENT confirmation of both the address-library resolution and
    //     the function's identity. By the same source comment's ordering, the
    //     call after Rumble::Update is the one that "Emits the last InputEvent"
    //     and the one after that "resets the global BSInputEventQueue" -- so
    //     +0x7B is the emit, exactly as on AE.
    //   0x140C150B0 + 0x7B = 0x140C1512B = `e8 d0 0c 00 00`, a 5-byte E8 rel32
    //     CALL to 0x140C15E00. It IS an instruction boundary: the preceding
    //     `48 8b ce` (mov rcx, rsi) occupies +0x78..+0x7A and the next
    //     instruction starts at +0x80. write_call<5> replaces a whole
    //     instruction here, not a mid-instruction slice.
    //   Entry register state at +0x7B is the AE state: rcx = rsi = the manager
    //     (which IS the BSTEventSource), and rdx = `lea rdx,[rsp+0x40]` (+0x67)
    //     whose slot was filled at +0x6C/+0x73 from [rax+0x380] off a
    //     rip-relative global. So `*a_events = nullptr` writes the CALLER'S
    //     STACK SLOT on SE too, not an engine global.
    //   Callee 0x140C15E00 is the same BSTEventSource notify body as AE's
    //     0x140CD9E00 -- same member offsets (+0x28 sink count, +0x48 lock,
    //     +0x50 reentry flag), rcx = source, rdx = the InputEvent** -- so the
    //     thunk signature is right on SE as well.
    //
    // 1.7.104.0 (F2b, 2026-10-05) -- id 68617 -> RVA 0xCF95F0 (the fork's MIT id
    //   table, revision 3; VerifiedAddresses.h row Board.PollInputDevices, whose
    //   generator check found `E8` at +0x7B and the same call target id):
    //   0x140CF95F0 + 0x7B = 0x140CF966B, an E8 rel32 CALL to 0x140CFA650, the
    //     same BSTEventSource notify body as 1.6.1170's 0x140CD9E00 (instruction
    //     identical, members +0x10/+0x18/+0x28/+0x48/+0x50). rcx = the manager,
    //     rdx = &[rsp+0x40], the caller's stack slot filled from the queue head.
    //   The function differs from 1.6.1170 only in what MFO never touches: six
    //     device slots (loop 4 -> 6), the event queue's head read at +0x558
    //     (was +0x380) and two manager fields (+0xE0 -> +0xF0, +0x88 -> +0x98).
    //   Everything Feed() reads is unchanged on 1.7.104: InputEvent device
    //     +0x08 / eventType +0x0C / next +0x10, ButtonEvent userEvent +0x18 /
    //     idCode +0x20 / value +0x28 / heldDownSecs +0x2C, mouse-move and
    //     thumbstick x/y +0x28/+0x2C, event types 0-5 (the three new kinds are
    //     APPENDED as 6-8 and fail Feed's type checks), devices keyboard 0 /
    //     mouse 1 / gamepad 2 (the enum grew after them). Proof addresses in
    //     Docs/ENGINE_NOTES.md section 0.49.
    //
    // Any other runtime gets the sink + ControlMap path unchanged. Do NOT widen
    // this gate without disassembling that runtime's 68617/67315 first.
    void InstallInputHook() {
        const auto& mod = REL::Module::get();
        const auto  ver = mod.version();
        if (REL::Module::IsVR()) {
            spdlog::warn("[overlay-probe] VR runtime ({}) -- input trampoline REFUSED", ver.string());
            return;
        }
        // Build is deliberately ignored on both: 1.6.1170.0 and 1.5.97.0 are the
        // only builds shipped under those patch numbers, and matching on the
        // build too would silently drop us to the sink path if a repack reported
        // 1.6.1170.1. The two runtimes are SEPARATE branches on purpose -- each
        // is licensed by its own disassembly above, and neither vouches for the
        // other.
        // 1.6.1179 (GOG) is exact: PollInputDevices (68617) is 1.6.1170's, byte for byte, with the same call at +0x7B.
        const bool isAE1170 = (ver.major() == 1 && ver.minor() == 6 && ver.patch() == 1170) || Runtime::IsVerified1_6_1179();
        const bool isSE597  = (ver.major() == 1 && ver.minor() == 5 && ver.patch() == 97);
        // F2b: 1.7.104 is EXACT (all four fields): it is only ever loaded through the
        // MIT id table, which is bound to the one Steam 1.7.104.0 executable.
        const bool is17104  = Runtime::IsVerified1_7_104();
        if (!isAE1170 && !isSE597 && !is17104) {
            spdlog::warn("[overlay-probe] runtime {} -- input trampoline NOT installed "
                         "(+0x7B verified on 1.6.1170, 1.6.1179, 1.5.97 and 1.7.104 only); using the input sink "
                         "+ ControlMap path", ver.string());
            return;
        }

        // mit-3.7 F1: the function the call site lives in must be a verified
        // address (VerifiedAddresses.h row Board.PollInputDevices; the +0x7B E8 is
        // checked offline by the generator). Refused -> same as an unverified
        // runtime: no trampoline, the input sink + ControlMap path at kDataLoaded.
        {
            const REL::Relocation<std::uintptr_t> fn{ REL::RelocationID(67315, 68617) };
            if (!Runtime::SeatVerified(fn.address(), "Board.PollInputDevices")) {
                spdlog::error("[overlay-probe] runtime {} -- input trampoline NOT installed (self-check refused "
                              "PollInputDevices); using the input sink + ControlMap path", ver.string());
                return;
            }
        }

        // 5-byte call -> one trampoline entry. Nothing else in MFO allocates the
        // SKSE trampoline (grep: this is the only AllocTrampoline in the plugin),
        // so this cannot double-allocate over another subsystem's reservation.
        SKSE::AllocTrampoline(64);
        // On 1.7.104 the AE id 68617 resolves through the MIT id table (the fork
        // files 1.7.x with AE), and the AE offset 0x7B applies (verified above).
        // RelocationID(se, ae) and VariantOffset(se, ae, vr) -- pinned 3.7.0
        // Relocation.h:1509 / :1427. On SE this resolves id 67315 out of
        // version-1-5-97-0.bin (load_file format 1, Relocation.h:1214) and adds
        // 0x7B; on AE it resolves 68617 out of versionlib-1-6-1170-0.bin and
        // adds 0x7B. The two slots happen to carry the same offset because the
        // two functions really are laid out identically, NOT because one value
        // was assumed to cover both.
        if (!WriteThunkCall<InputDispatchHook>(REL::RelocationID(67315, 68617),
                                               REL::VariantOffset(0x7B, 0x7B, 0x7B))) {
            spdlog::error("[overlay-probe] runtime {} -- using the input sink + ControlMap path", ver.string());
            return;
        }
        g_inputTrampoline.store(true);
        spdlog::info("[overlay-probe] input trampoline installed on {}+0x7B (runtime {}) -- "
                     "the board takes input outright; ControlMap sync disabled",
                     isSE597 ? "67315" : "68617", ver.string());   // 1.7.104: the AE id, 68617
    }

    void Install() {
        // REFUSE-AND-GATE before any install (item 4). The overlay was never
        // VR-safe (same as the combat vtable hooks, plugin.cpp:293-295); refuse
        // VR and name the runtime so the deck log says exactly what ran. The
        // vtable + sink path below carries ZERO game offsets, so on flat-screen
        // SE / AE / future runtimes it is version-independent -- the gate is
        // belt-and-suspenders plus the right place to refuse VR, and it now runs
        // BEFORE install (the old call-site trampolines installed unconditionally
        // before the version was even read).
        //
        // G1 (2026-10-04): EXACT builds only (was VR-only). The overlay carries no
        // offset of its own, but it rides CommonLib layouts that are only verified
        // on the exact builds (BSInputDeviceManager, ControlMap, the renderer
        // singleton), so "not VR" is not "verified". Any other build: refused, by
        // name. F2b: 1.7.104 joins (its input stack differs, but not in anything
        // the board reads: the renderer, the BSTEventSource at manager +0, the
        // event layouts and ControlMap's 1.7.104 arm were each compared against the
        // 1.7.104 executable, Docs/ENGINE_NOTES.md section 0.49).
        const auto& mod = REL::Module::get();
        if (!Runtime::Known()) {
            spdlog::warn("[overlay-probe] runtime {} not supported ({}) -- Field Kit overlay REFUSED",
                         mod.version().string(), Runtime::GateReason());
            return;
        }
        spdlog::info("[overlay-probe] install begin (runtime {}, flat-screen)", mod.version().string());

        // Input, path #1: the trampoline is already in (InstallInputHook, at
        // plugin load). It feeds the board itself and nulls the batch BEFORE the
        // dispatch this sink would ride, so registering the sink here would only
        // hand it an empty list -- and a second carrier for the same Feed() is
        // exactly the double-drive that caused the v2.0.x regressions. Skip it.
        if (g_inputTrampoline.load()) {
            spdlog::info("[overlay-probe] input sink NOT registered -- the trampoline feeds the board");
        } else if (auto* idm = RE::BSInputDeviceManager::GetSingleton()) {
            // Input, path #2: a version-independent BSTEventSink on
            // BSInputDeviceManager reads every device incl. gamepad. No byte
            // offset, but it can only OBSERVE -- SyncControlBlock consumes.
            idm->AddEventSink(InputSink::GetSingleton());
            spdlog::info("[overlay-probe] input sink registered on BSInputDeviceManager "
                         "(ControlMap consume path)");
        } else {
            spdlog::error("[overlay-probe] no BSInputDeviceManager -- input sink NOT registered");
        }
        // The WndProc swap (text glyphs / focus loss) is done later, in LazyInit,
        // and is unaffected by which input carrier is in use.

        // Present / ResizeBuffers: poll for the live swapchain, then patch vtable
        // slots 8 / 13. Deferred to a task because the swapchain may not be up the
        // instant Install() runs at kDataLoaded.
        TryInstallHooks();
        spdlog::info("[overlay-probe] install kicked (swapchain poll running)");
    }

}
