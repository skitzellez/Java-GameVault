// Copyright (c) 2026 Skitzelles - part of Game Vault, https://github.com/skitzellez/xbox-game-vault
// PolyForm Noncommercial License 1.0.0: not for sale, and this notice stays in every copy.
// Game Vault · Java (beta): Java desktop programs on the Xbox in Dev Mode, Old School RuneScape through RuneLite
// built in. A full Java VM (Microsoft's OpenJDK 17) runs inside the app; AWT/Swing draw through Caciocavallo and
// come to the TV through a D3D11 swap chain; the pad, the Xbox keyboard and XAudio2 sound are wired in here, and the
// Jagex Account sign-in runs in the console's WebView2. Not made or approved by Jagex or RuneLite.
// The package holds jre\ (OpenJDK), app\probe.jar (the shell), app\desktop-patch.jar + base-patch.jar (Caciocavallo
// and our OpenJDK changes, GPLv2 + Classpath Exception, source in java\), app\RuneLite.jar (RuneLite's launcher).
// Log: LocalState\host.log (this file's log + JVM output).

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.Security.Cryptography.h>
#include <winrt/Windows.Security.Cryptography.Core.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Headers.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Text.Core.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Microsoft.Web.WebView2.Core.h>
#include <windows.ui.composition.interop.h>
#include <windows.graphics.interop.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <d2d1.h>
#pragma comment(lib, "d2d1.lib")
#include <delayimp.h>
#include <mutex>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <share.h>
#include <cstdarg>
#include <string>
#include <vector>
#include <thread>
#include "jni.h"
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#include <xaudio2.h>
#include <atomic>
#pragma comment(lib, "xaudio2.lib")

using namespace winrt;
using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::UI::Core;

namespace {

FILE* g_log = nullptr;
std::wstring g_local;
std::wstring g_jar;                       // a .jar to run (from the link); empty = Old School RuneScape (RuneLite)
bool g_j2me = false;                      // a Java phone game (link j2me=1): FreeJ2ME-Plus runs it, saves in LocalState\j2me
std::wstring g_exitUri = L"gamevault:";   // where View + Menu goes back to (the link's launchOnExit)
std::atomic<bool> g_javaStarted{false};
std::atomic<bool> g_quit{false};       // leaving: the window loop in Run stops

// TV output: a 1280x720 BGRA swap chain on the app's CoreWindow, stretched to the screen.
// Java's int ARGB pixels are B,G,R,A bytes in memory = DXGI_FORMAT_B8G8R8A8_UNORM, so they copy straight in.
const int kW = 1280, kH = 720;
winrt::com_ptr<ID3D11Device> g_dev;
winrt::com_ptr<ID3D11DeviceContext> g_ctx;
winrt::com_ptr<IDXGISwapChain1> g_swap;
long g_frames = 0;
// composition: the sign-in page (WebView2) draws through it; after it, the game picture may too (MakeSwapChain)
winrt::Windows::UI::Composition::Compositor g_comp{nullptr};
winrt::Windows::UI::Composition::CompositionTarget g_target{nullptr};

void Log(const char* fmt, ...) {
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

std::string Narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}

std::string Fwd(std::wstring w) {
    for (auto& c : w) if (c == L'\\') c = L'/';
    return Narrow(w);
}

// JVM's own printf output (warnings, crash notes) goes to our log
jint JNICALL JvmPrintf(FILE*, const char* fmt, va_list ap) {
    if (!g_log) return 0;
    int r = vfprintf(g_log, fmt, ap);
    fflush(g_log);
    return r;
}
void BackFromJvmExit();
void JNICALL JvmExit(jint code) {
    Log("JVM exit hook: code %d", code);
    // the program closed itself (System.exit): the process ends right after this, so Game Vault is opened here and
    // now (12-08: a phone game that closed left the player on the Xbox home, Game Vault not running)
    BackFromJvmExit();
}
void JNICALL JvmAbort() {
    Log("JVM abort hook");
}

void Log(const char* fmt, ...);

bool MakeSwapChain(CoreWindow const& win) {
    D3D_FEATURE_LEVEL fl;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                   nullptr, 0, D3D11_SDK_VERSION, g_dev.put(), &fl, g_ctx.put());
    if (FAILED(hr)) { Log("D3D11CreateDevice failed 0x%08lx", hr); return false; }
    auto dxgiDev = g_dev.as<IDXGIDevice>();
    winrt::com_ptr<IDXGIAdapter> adapter;
    dxgiDev->GetAdapter(adapter.put());
    winrt::com_ptr<IDXGIFactory2> factory;
    adapter->GetParent(IID_PPV_ARGS(factory.put()));
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = kW;
    d.Height = kH;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.Scaling = DXGI_SCALING_STRETCH;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    hr = factory->CreateSwapChainForCoreWindow(g_dev.get(), winrt::get_unknown(win), &d, nullptr, g_swap.put());
    if (SUCCEEDED(hr)) { Log("swap chain %dx%d ready", kW, kH); return true; }
    Log("CreateSwapChainForCoreWindow failed 0x%08lx", hr);
    // after the sign-in page the window may already belong to composition: show the picture as a visual instead
    if (!g_comp) return false;
    d.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    hr = factory->CreateSwapChainForComposition(g_dev.get(), &d, nullptr, g_swap.put());
    if (FAILED(hr)) { Log("CreateSwapChainForComposition failed 0x%08lx", hr); return false; }
    try {
        namespace WUC = winrt::Windows::UI::Composition;
        auto interop = g_comp.as<ABI::Windows::UI::Composition::ICompositorInterop>();
        winrt::com_ptr<ABI::Windows::UI::Composition::ICompositionSurface> surf;
        hr = interop->CreateCompositionSurfaceForSwapChain(g_swap.get(), surf.put());
        if (FAILED(hr)) { Log("CreateCompositionSurfaceForSwapChain failed 0x%08lx", hr); return false; }
        auto brush = g_comp.CreateSurfaceBrush(surf.as<WUC::ICompositionSurface>());
        brush.Stretch(WUC::CompositionStretch::Fill);
        auto sprite = g_comp.CreateSpriteVisual();
        sprite.Brush(brush);
        sprite.RelativeSizeAdjustment({1.0f, 1.0f});
        g_target = g_comp.CreateTargetForCurrentView();
        g_target.Root(sprite);
        Log("swap chain %dx%d ready (composition)", kW, kH);
        return true;
    } catch (winrt::hresult_error const& e) {
        Log("composition picture failed 0x%08lx", (unsigned long)e.code());
        return false;
    }
}

// Probe.present(int[] argb, int w, int h): called from Java about 30 times a second
void JNICALL NativePresent(JNIEnv* env, jclass, jintArray px, jint w, jint h) {
    if (!g_swap || w != kW || h != kH) return;
    winrt::com_ptr<ID3D11Texture2D> back;
    if (FAILED(g_swap->GetBuffer(0, IID_PPV_ARGS(back.put())))) return;
    void* p = env->GetPrimitiveArrayCritical(px, nullptr);
    if (!p) return;
    g_ctx->UpdateSubresource(back.get(), 0, nullptr, p, w * 4, 0);
    env->ReleasePrimitiveArrayCritical(px, p, JNI_ABORT);
    g_swap->Present(1, 0);
    if (++g_frames % 300 == 1) Log("presented frame %ld at %lu ms", g_frames, GetTickCount());
}

// ---- input: CoreWindow mouse/keyboard + Gamepad, turned into simple events Java replays with java.awt.Robot ----
// event = 3 ints {type, a, b}: 1 move to (a,b) in 1280x720, 2 button a down, 3 button a up (1 left, 3 right),
// 4 wheel a notches, 5 key a down, 6 key a up (a = java.awt.event.KeyEvent VK code), 7 type character a
// (from the Xbox on-screen keyboard)
std::mutex g_inMu;
std::vector<int> g_events;
float g_px = kW / 2.0f, g_py = kH / 2.0f;   // shared pointer: mouse and left stick both move it

void Push(int t, int a, int b) {
    g_events.push_back(t); g_events.push_back(a); g_events.push_back(b);
}

int JavaVk(int v) {   // Windows VirtualKey -> java.awt.event.KeyEvent VK_*
    if ((v >= 'A' && v <= 'Z') || (v >= '0' && v <= '9')) return v;
    switch (v) {
    case 8: case 9: case 27: case 32: case 33: case 34: case 35: case 36:
    case 37: case 38: case 39: case 40: case 16: case 17: case 18: return v;
    case 13: return 10;          // Enter
    case 46: return 127;         // Delete
    case 45: return 155;         // Insert
    case 160: case 161: return 16;
    case 162: case 163: return 17;
    case 164: case 165: return 18;
    case 186: return 59; case 187: return 61; case 188: return 44; case 189: return 45;
    case 190: return 46; case 191: return 47; case 192: return 192;
    case 219: return 91; case 220: return 92; case 221: return 93; case 222: return 222;
    }
    if (v >= 112 && v <= 123) return v;   // F1-F12
    return 0;
}

// a key that makes a character (letter, digit, space or punctuation). A physical USB keyboard's typed character
// comes through CharacterReceived instead of here, so the real symbol and keyboard layout are used, like a PC.
bool PrintableVk(int win) {
    if ((win >= 'A' && win <= 'Z') || (win >= '0' && win <= '9')) return true;
    if (win == 32) return true;   // space
    switch (win) {
    case 186: case 187: case 188: case 189: case 190: case 191: case 192:
    case 219: case 220: case 221: case 222: return true;
    }
    return false;
}

// Ctrl / Alt held on a USB keyboard: then even letter keys are sent as keys (so shortcuts reach the game)
std::atomic<bool> g_ctrlDown{false}, g_altDown{false};


// ---- on-screen keyboard: View on the pad opens the Xbox keyboard; what is typed goes to Java as characters ----
using namespace winrt::Windows::UI::Text::Core;
using winrt::Windows::UI::ViewManagement::InputPane;
CoreDispatcher g_disp{nullptr};
CoreTextEditContext g_text{nullptr};
std::wstring g_kb;                       // the text the keyboard thinks is in our "text box"
std::atomic<bool> g_kbOpen{false};

void PushKey(int vk) { Push(5, vk, 0); Push(6, vk, 0); }
namespace web {   // the sign-in page (below): while it is open, the keyboard types into it
bool Active();
bool Controlled();
winrt::fire_and_forget AskKeyboard();
void SetText(std::wstring const& text);
winrt::fire_and_forget Enter();
void Fit(float covered);
void KeyboardClosed();
}
ULONGLONG g_kbOpenedAt = 0;   // the keyboard closes and opens again while it moves to our box: that close is ignored

// keyboard shows/hides (UI thread; once). The sign-in page moves up above the keyboard instead of sitting behind
// it, and a keyboard the page opened by itself is taken over (12-08: the page's own one typed letters twice)
void HookPane() {
    static bool done = false;
    if (done) return;
    done = true;
    InputPane::GetForCurrentView().Showing([](auto&&, winrt::Windows::UI::ViewManagement::InputPaneVisibilityEventArgs const& a) {
        a.EnsuredFocusedElementInView(true);
        if (!web::Active()) return;
        // the Xbox keyboard tells apps 0 for what it covers: then the bottom half is taken as covered
        float cov = a.OccludedRect().Height;
        if (cov <= 0) cov = CoreWindow::GetForCurrentThread().Bounds().Height * 0.5f;
        web::Fit(cov);
    });
    InputPane::GetForCurrentView().Hiding([](auto&&, auto&&) {
        if (GetTickCount64() - g_kbOpenedAt < 700) return;
        g_kbOpen = false;
        Log("keyboard closed");
        if (web::Active()) { web::KeyboardClosed(); web::Fit(0); }
    });
}

// the Xbox keyboard on our own "text box" (UI thread). prefill = what is already in the box (the sign-in page);
// password = the keyboard hides the letters
void OpenKeyboard(std::wstring const& prefill, bool password) {
    if (!g_text) {
        g_text = CoreTextServicesManager::GetForCurrentView().CreateEditContext();
        g_text.InputScope(CoreTextInputScope::Text);
        g_text.TextRequested([](auto&&, CoreTextTextRequestedEventArgs const& a) {
            auto r = a.Request();
            auto rg = r.Range();
            size_t n = g_kb.size();
            size_t st = (std::min)((size_t)(std::max)(rg.StartCaretPosition, 0), n);
            size_t en = (std::min)((size_t)(std::max)(rg.EndCaretPosition, 0), n);
            r.Text(winrt::hstring(g_kb.substr(st, en > st ? en - st : 0)));
        });
        g_text.SelectionRequested([](auto&&, CoreTextSelectionRequestedEventArgs const& a) {
            CoreTextRange sel{(int32_t)g_kb.size(), (int32_t)g_kb.size()};
            a.Request().Selection(sel);
        });
        g_text.TextUpdating([](auto&&, CoreTextTextUpdatingEventArgs const& a) {
            auto rg = a.Range();
            std::wstring t = a.Text().c_str();
            size_t n = g_kb.size();
            size_t st = (std::min)((size_t)(std::max)(rg.StartCaretPosition, 0), n);
            size_t en = (std::min)((std::max)((size_t)(std::max)(rg.EndCaretPosition, 0), st), n);
            // the game and the page only know "type at the end" and Backspace. The keyboard often swaps a whole word
            // for the same word (suggestions): only what really changed is sent, or letters come out twice (12-07).
            std::wstring now = g_kb.substr(0, st) + t + g_kb.substr(en);
            size_t same = 0;
            while (same < n && same < now.size() && g_kb[same] == now[same]) same++;
            std::wstring retype = now.substr(same);
            st = same;
            if (web::Active()) {
                // the sign-in page: the box picked is set to exactly this text (12-08: letters still came out
                // twice and the page's own typing is now blocked while the keyboard is up)
                if (web::Controlled()) web::SetText(now);
            } else {
                std::lock_guard<std::mutex> l(g_inMu);
                for (size_t i = st; i < n; i++) PushKey(8);
                for (wchar_t c : retype) {
                    if (c == L'\r' || c == L'\n') PushKey(10);
                    else Push(7, (int)c, 0);
                }
            }
            g_kb = now;
            a.Result(CoreTextTextUpdatingResult::Succeeded);
        });
        g_text.SelectionUpdating([](auto&&, CoreTextSelectionUpdatingEventArgs const& a) {
            a.Result(CoreTextSelectionUpdatingResult::Succeeded);
        });
        g_text.FocusRemoved([](auto&&, auto&&) { g_kbOpen = false; });
    }
    HookPane();
    g_kbOpenedAt = GetTickCount64();
    g_text.NotifyFocusLeave();
    g_text.InputScope(password ? CoreTextInputScope::Password : CoreTextInputScope::Text);
    g_kb = prefill;
    g_text.NotifyFocusEnter();
    bool ok = InputPane::GetForCurrentView().TryShow();
    g_kbOpen = ok;
    Log("keyboard open -> %d", ok ? 1 : 0);
}

void ShowKeyboard() {   // UI thread
    // the sign-in page: its own keyboard types into the box picked (12-08: taking it over fought the page)
    if (web::Active()) { HookPane(); InputPane::GetForCurrentView().TryShow(); return; }
    OpenKeyboard(L"", false);
}

void HideKeyboard() {   // UI thread
    InputPane::GetForCurrentView().TryHide();
    if (g_text) g_text.NotifyFocusLeave();
    g_kbOpen = false;
}

void RunState(const char* state);   // (below)
void RequestExit() {   // any thread: back to Game Vault (the link's launchOnExit), then quit
    static std::atomic<bool> once{false};
    if (once.exchange(true) || !g_disp) return;
    g_quit = true;
    RunState("closed");
    Log("View + Menu: back to %s", Narrow(g_exitUri).c_str());
    g_disp.RunAsync(CoreDispatcherPriority::Normal, [] {
        try {
            winrt::Windows::System::Launcher::LaunchUriAsync(winrt::Windows::Foundation::Uri(winrt::hstring(g_exitUri)))
                .Completed([](auto&&, auto&&) { CoreApplication::Exit(); });
        } catch (...) { CoreApplication::Exit(); }
    });
}

// from the JVM's exit hook (a Java thread): the link is opened on the window's thread, as RequestExit does (from the
// Java thread itself it threw), and this waits for it, up to 5 s, before the process ends
void BackFromJvmExit() {
    if (g_quit.exchange(true) || !g_disp) return;   // View + Menu already went back
    RunState("closed");
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_disp.RunAsync(CoreDispatcherPriority::High, [done] {
        try {
            winrt::Windows::System::Launcher::LaunchUriAsync(winrt::Windows::Foundation::Uri(winrt::hstring(g_exitUri)))
                .Completed([done](auto&&, auto&&) { SetEvent(done); });
        } catch (winrt::hresult_error const& e) {
            Log("JVM exit: link failed 0x%08lx", (unsigned long)e.code());
            SetEvent(done);
        }
    });
    DWORD w = WaitForSingleObject(done, 5000);
    Log("JVM exit: back to %s (%s)", Narrow(g_exitUri).c_str(), w == WAIT_OBJECT_0 ? "sent" : "timed out");
}

void RequestKeyboard() {   // any thread
    if (g_disp) g_disp.RunAsync(CoreDispatcherPriority::Normal, [] { try { ShowKeyboard(); } catch (winrt::hresult_error const& e) { Log("keyboard failed 0x%08lx", (unsigned long)e.code()); } });
}

void HookInput(CoreWindow const& w) {
    g_disp = w.Dispatcher();
    auto toScreen = [](CoreWindow const& win, winrt::Windows::Foundation::Point p) {
        auto b = win.Bounds();
        g_px = std::clamp(p.X * kW / b.Width, 0.0f, kW - 1.0f);
        g_py = std::clamp(p.Y * kH / b.Height, 0.0f, kH - 1.0f);
    };
    w.PointerMoved([toScreen](CoreWindow const& win, PointerEventArgs const& e) {
        std::lock_guard<std::mutex> l(g_inMu);
        toScreen(win, e.CurrentPoint().Position());
        Push(1, (int)g_px, (int)g_py);
    });
    static bool lDown = false, rDown = false;
    auto buttons = [toScreen](CoreWindow const& win, PointerEventArgs const& e) {
        std::lock_guard<std::mutex> l(g_inMu);
        toScreen(win, e.CurrentPoint().Position());
        Push(1, (int)g_px, (int)g_py);
        auto pr = e.CurrentPoint().Properties();
        bool nl = pr.IsLeftButtonPressed(), nr = pr.IsRightButtonPressed();
        if (nl != lDown) { Push(nl ? 2 : 3, 1, 0); lDown = nl; }
        if (nr != rDown) { Push(nr ? 2 : 3, 3, 0); rDown = nr; }
    };
    w.PointerPressed(buttons);
    w.PointerReleased(buttons);
    w.PointerWheelChanged([](CoreWindow const&, PointerEventArgs const& e) {
        std::lock_guard<std::mutex> l(g_inMu);
        int d = e.CurrentPoint().Properties().MouseWheelDelta();
        Push(4, d > 0 ? -1 : 1, 0);
    });
    w.KeyDown([](CoreWindow const&, KeyEventArgs const& e) {
        int win = (int)e.VirtualKey();
        int vk = JavaVk(win);   // gamepad buttons (VirtualKey 195+) map to 0 and are skipped
        if (!vk) return;
        // the on-screen keyboard sends each letter twice (as text and as a key): while it is open only the
        // text counts, except Enter
        if (g_kbOpen && vk != 10) { e.Handled(true); return; }
        if (web::Active()) {   // the sign-in page: only the on-screen keyboard's Enter is ours
            if (vk == 10 && g_kbOpen) { web::Enter(); HideKeyboard(); }
            e.Handled(true);
            return;
        }
        if (vk == 17) g_ctrlDown = true;
        if (vk == 18) g_altDown = true;
        // a USB keyboard's letters, digits and symbols come through CharacterReceived (below) as real characters,
        // so they type with the right layout and case. Only the raw key is sent here for navigation and function
        // keys, or when Ctrl/Alt is held so shortcuts still reach the game. Printable keys are left un-Handled so
        // the character event still fires.
        if (!PrintableVk(win) || g_ctrlDown || g_altDown) {
            { std::lock_guard<std::mutex> l(g_inMu); Push(5, vk, 0); }
            e.Handled(true);
            if (vk == 10 && g_kbOpen) HideKeyboard();   // Enter on the on-screen keyboard sends the chat line
        }
    });
    w.KeyUp([](CoreWindow const&, KeyEventArgs const& e) {
        int win = (int)e.VirtualKey();
        int vk = JavaVk(win);
        if (!vk) return;
        if (g_kbOpen && vk != 10) { e.Handled(true); return; }
        if (web::Active()) { e.Handled(true); return; }
        bool combo = g_ctrlDown || g_altDown;
        if (vk == 17) g_ctrlDown = false;
        if (vk == 18) g_altDown = false;
        if (!PrintableVk(win) || combo) {
            { std::lock_guard<std::mutex> l(g_inMu); Push(6, vk, 0); }
            e.Handled(true);
        }
    });
    // a USB keyboard typing a character: send the real character (any letter, capital or symbol, whatever the
    // keyboard layout) to whatever has focus, the same way the on-screen keyboard does. Enter, Backspace, Tab and
    // Escape are non-printable keys handled in KeyDown above, so they are skipped here to avoid double input.
    w.CharacterReceived([](CoreWindow const&, CharacterReceivedEventArgs const& e) {
        if (g_kbOpen || web::Active()) return;   // those paths send their own characters
        wchar_t c = (wchar_t)e.KeyCode();
        if (c < 32 || c == 127) return;
        std::lock_guard<std::mutex> l(g_inMu);
        Push(7, (int)c, 0);
    });
    // B on the pad would otherwise ask the shell to go back
    winrt::Windows::UI::Core::SystemNavigationManager::GetForCurrentView().BackRequested(
        [](auto&&, BackRequestedEventArgs const& e) { e.Handled(true); });
}

// Gamepad as a mouse: left stick pointer, A / LT left click, X / RT right click, B Escape, right stick arrow keys,
// LB/RB wheel, D-pad arrow keys
using winrt::Windows::Gaming::Input::Gamepad;
using winrt::Windows::Gaming::Input::GamepadButtons;
GamepadButtons g_lastButtons = GamepadButtons::None;
int g_lastArrows = 0;

void PollPad() {
    auto pads = Gamepad::Gamepads();
    if (pads.Size() == 0) return;
    auto r = pads.GetAt(0).GetCurrentReading();
    std::lock_guard<std::mutex> l(g_inMu);
    double x = r.LeftThumbstickX, y = r.LeftThumbstickY, m = std::sqrt(x * x + y * y);
    // hold the left stick in (L3) for pixel-fine aiming, like slowing a mouse down
    bool precise = (r.Buttons & GamepadButtons::LeftThumbstick) == GamepadButtons::LeftThumbstick;
    if (m > 0.14 && !g_kbOpen) {
        double k = (m - 0.14) / 0.86;
        double speed = 1.5 + 30.0 * k * k;   // fine near the middle for clicks, fast across the whole screen
        if (precise) speed *= 0.4;
        g_px = std::clamp((float)(g_px + x / m * speed * k), 0.0f, kW - 1.0f);
        g_py = std::clamp((float)(g_py - y / m * speed * k), 0.0f, kH - 1.0f);
        Push(1, (int)g_px, (int)g_py);
    }
    auto b = r.Buttons, old = g_lastButtons;
    // Game Vault 12-07 (bizzle6791 10-28: one combo back to Game Vault in every emulator): Menu + LB + RB, 2 s
    {
        static ULONGLONG quickSinceA = 0;
        const uint32_t q = (uint32_t)(GamepadButtons::Menu | GamepadButtons::LeftShoulder | GamepadButtons::RightShoulder);
        const uint32_t bb = (uint32_t)b;
        if ((bb & q) == q && !(bb & (uint32_t)GamepadButtons::View)) {
            if (!quickSinceA) quickSinceA = GetTickCount64();
            else if (GetTickCount64() - quickSinceA > 2000) { quickSinceA = 0; RequestExit(); }
        } else quickSinceA = 0;
    }
    bool view = (b & GamepadButtons::View) == GamepadButtons::View, menu = (b & GamepadButtons::Menu) == GamepadButtons::Menu;
    static ULONGLONG viewSince = 0, comboSince = 0;
    static bool viewSpoiled = false;    // Menu was pressed during this View press: no keyboard
    if (view && (old & GamepadButtons::View) != GamepadButtons::View) { viewSince = GetTickCount64(); viewSpoiled = false; }
    if (view && menu) viewSpoiled = true;
    if (!view && (old & GamepadButtons::View) == GamepadButtons::View && !viewSpoiled && !g_kbOpen &&
        GetTickCount64() - viewSince < 1000)
        RequestKeyboard();
    if (view && menu) {
        if (!comboSince) comboSince = GetTickCount64();
        else if (GetTickCount64() - comboSince > 1500) { comboSince = 0; RequestExit(); }
    } else {
        comboSince = 0;
    }
    if (g_kbOpen) {   // the keyboard owns the pad: no clicks, no camera; let go of held arrows
        const int held[4] = {37, 39, 38, 40};
        for (int i = 0; i < 4; i++) if (g_lastArrows & (1 << i)) Push(6, held[i], 0);
        g_lastArrows = 0;
        g_lastButtons = b;
        return;
    }
    auto edge = [&](GamepadButtons bit, auto down, auto up) {
        bool now = (b & bit) == bit, was = (old & bit) == bit;
        if (now && !was) down();
        if (!now && was) up();
    };
    edge(GamepadButtons::A, [] { Push(2, 1, 0); }, [] { Push(3, 1, 0); });
    edge(GamepadButtons::X, [] { Push(2, 3, 0); }, [] { Push(3, 3, 0); });
    edge(GamepadButtons::B, [] { Push(5, 27, 0); }, [] { Push(6, 27, 0); });
    g_lastButtons = b;
    // LB zoom in, RB zoom out: one wheel step on the press; held, more steps follow after a short wait, as if the
    // wheel were turned by hand (camera zoom stays on this side: the game server never sees it)
    static ULONGLONG zoomAt = 0;
    static int zoomWas = 0;
    int zoom = (b & GamepadButtons::LeftShoulder) == GamepadButtons::LeftShoulder ? -1
             : (b & GamepadButtons::RightShoulder) == GamepadButtons::RightShoulder ? 1 : 0;
    ULONGLONG tick = GetTickCount64();
    if (zoom && zoom != zoomWas) { Push(4, zoom, 0); zoomAt = tick + 300; }
    else if (zoom && tick >= zoomAt) { Push(4, zoom, 0); zoomAt = tick + 90; }
    zoomWas = zoom;
    // triggers: RT left click, LT right click (press past 50%, let go under 30%)
    static bool lt = false, rt = false;
    bool nlt = lt ? r.LeftTrigger > 0.3 : r.LeftTrigger > 0.5;
    bool nrt = rt ? r.RightTrigger > 0.3 : r.RightTrigger > 0.5;
    if (nrt != rt) { Push(nrt ? 2 : 3, 1, 0); rt = nrt; }
    if (nlt != lt) { Push(nlt ? 2 : 3, 3, 0); lt = nlt; }
    // arrows from right stick or d-pad: bit 1 left, 2 right, 4 up, 8 down
    int arrows = 0;
    if (r.RightThumbstickX < -0.5 || (b & GamepadButtons::DPadLeft) == GamepadButtons::DPadLeft) arrows |= 1;
    if (r.RightThumbstickX > 0.5 || (b & GamepadButtons::DPadRight) == GamepadButtons::DPadRight) arrows |= 2;
    if (r.RightThumbstickY > 0.5 || (b & GamepadButtons::DPadUp) == GamepadButtons::DPadUp) arrows |= 4;
    if (r.RightThumbstickY < -0.5 || (b & GamepadButtons::DPadDown) == GamepadButtons::DPadDown) arrows |= 8;
    const int vks[4] = {37, 39, 38, 40};
    for (int i = 0; i < 4; i++) {
        bool now = arrows & (1 << i), was = g_lastArrows & (1 << i);
        if (now && !was) Push(5, vks[i], 0);
        if (!now && was) Push(6, vks[i], 0);
    }
    g_lastArrows = arrows;
}

// Probe.input(int[] out): fills out with queued events, returns how many ints were written
jint JNICALL NativeInput(JNIEnv* env, jclass, jintArray out) {
    try { PollPad(); } catch (...) {}
    std::lock_guard<std::mutex> l(g_inMu);
    jint cap = env->GetArrayLength(out);
    jint n = (jint)std::min<size_t>(g_events.size(), (size_t)(cap - cap % 3));
    if (n > 0) {
        env->SetIntArrayRegion(out, 0, n, g_events.data());
        g_events.erase(g_events.begin(), g_events.begin() + n);
    }
    return n;
}

HMODULE LoadPkg(const wchar_t* rel) {
    HMODULE m = LoadPackagedLibrary(rel, 0);
    Log("LoadPackagedLibrary %s -> %s (err %lu)", Narrow(rel).c_str(), m ? "ok" : "FAILED", m ? 0 : GetLastError());
    return m;
}

typedef jint(JNICALL* CreateVm)(JavaVM**, void**, void*);

// A launcher in the package may start this app from this module (JavaTopMain, beside wWinMain) and pass this table.
struct JavaBaseApi {
    uint32_t size, version;
    void (*log)(const wchar_t* line);
    const char* (*av_version_info)();
    const wchar_t* local_folder;
    uint8_t* top_base;
    uint64_t top_size;
    const wchar_t* top_version;
    const wchar_t* top_from;
    void (*mark_good)();
    void (*set_crash_filter)(long (*filter)(void* exception_pointers));
};
const JavaBaseApi* g_base = nullptr;

// how the last run ended (LocalState\run_state.txt): running, closed, suspended or crashed
void RunState(const char* state) {
    try {
        std::wstring path = std::wstring(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path().c_str()) + L"\\run_state.txt";
        HANDLE f = CreateFile2(path.c_str(), GENERIC_WRITE, 0, CREATE_ALWAYS, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD w = 0;
            WriteFile(f, state, (DWORD)strlen(state), &w, nullptr);
            FlushFileBuffers(f);
            CloseHandle(f);
        }
    } catch (...) {}
}

#ifdef JAVA_FILES_INSIDE
// this module carries its own Java files (probe.jar, the patches, xbox.security): out\appfiles.inc
struct AppFile { const wchar_t* name; const unsigned char* data; size_t size; };
#include "../out/appfiles.inc"
#endif

// where our own Java files are: the package's app folder, or, when this module is not the package's own copy, the
// files it carries, written once to LocalState\app-<version>
std::wstring OwnFiles(std::wstring const& pkg) {
#ifdef JAVA_FILES_INSIDE
    if (g_base && g_base->version >= 2 && g_base->top_version && g_base->top_from && wcscmp(g_base->top_from, L"bundled") != 0) {
        std::wstring ver = g_base->top_version, dir = g_local + L"\\app-" + ver;
        CreateDirectoryW(dir.c_str(), nullptr);
        bool ok = true;
        for (auto const& f : kAppFiles) {
            std::wstring path = dir + L"\\" + f.name;
            WIN32_FILE_ATTRIBUTE_DATA a{};
            if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) && a.nFileSizeLow == f.size && !a.nFileSizeHigh) continue;
            std::wstring part = path + L".part";
            HANDLE h = CreateFile2(part.c_str(), GENERIC_WRITE, 0, CREATE_ALWAYS, nullptr);
            DWORD w = 0;
            bool wrote = h != INVALID_HANDLE_VALUE && WriteFile(h, f.data, (DWORD)f.size, &w, nullptr) && w == f.size;
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            if (!wrote || !MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) { ok = false; break; }
        }
        if (ok) {   // the other versions' copies go
            WIN32_FIND_DATAW fd;
            HANDLE h = FindFirstFileExW((g_local + L"\\app-*").c_str(), FindExInfoBasic, &fd, FindExSearchLimitToDirectories, nullptr, 0);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    std::wstring n = fd.cFileName, old = g_local + L"\\" + n;
                    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || n == L"app-" + ver) continue;
                    WIN32_FIND_DATAW f2;
                    HANDLE h2 = FindFirstFileExW((old + L"\\*").c_str(), FindExInfoBasic, &f2, FindExSearchNameMatch, nullptr, 0);
                    if (h2 != INVALID_HANDLE_VALUE) {
                        do { DeleteFileW((old + L"\\" + f2.cFileName).c_str()); } while (FindNextFileW(h2, &f2));
                        FindClose(h2);
                    }
                    RemoveDirectoryW(old.c_str());
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
            Log("own files: %s", Narrow(dir).c_str());
            return dir;
        }
        Log("own files could not be written: the package's are used");
    }
#endif
    return pkg + L"\\app";
}


// ---- sound: Java's XboxAudio line (com.sun.media.sound.XboxAudio) -> ring buffer -> XAudio2 ----
namespace snd {
std::mutex mu;
std::vector<uint8_t> ring;          // capacity = the line's buffer size
size_t head = 0, count = 0;
std::atomic<long> inVoice{0};       // bytes handed to XAudio2, not yet heard
std::atomic<long long> played{0};   // bytes heard since open
std::atomic<bool> running{false}, alive{false};
IXAudio2* xa = nullptr;
IXAudio2MasteringVoice* master = nullptr;
IXAudio2SourceVoice* voice = nullptr;
std::thread feeder;
const int NBUF = 4;
std::vector<uint8_t> bufs[NBUF];
size_t chunk = 0;
size_t frame = 4;

struct Callback : IXAudio2VoiceCallback {
    void __stdcall OnBufferEnd(void* ctx) override { long n = (long)(intptr_t)ctx; inVoice -= n; played += n; }
    void __stdcall OnVoiceProcessingPassStart(UINT32) override {}
    void __stdcall OnVoiceProcessingPassEnd() override {}
    void __stdcall OnStreamEnd() override {}
    void __stdcall OnBufferStart(void*) override {}
    void __stdcall OnLoopEnd(void*) override {}
    void __stdcall OnVoiceError(void*, HRESULT hr) override { Log("sound: voice error 0x%08lx", (unsigned long)hr); }
} cb;

void Feed() {
    int next = 0, peak = 0;
    DWORD lastLog = GetTickCount();
    while (alive) {
        if (running && voice) {
            XAUDIO2_VOICE_STATE st;
            voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            UINT32 queued = st.BuffersQueued;
            while (queued < NBUF - 1) {
                size_t n;
                {
                    std::lock_guard<std::mutex> g(mu);
                    n = (std::min)(count, chunk);
                    uint8_t* d = bufs[next].data();
                    size_t cap = ring.size();
                    for (size_t i = 0; i < n;) {
                        size_t part = (std::min)(n - i, cap - head);
                        memcpy(d + i, ring.data() + head, part);
                        head = (head + part) % cap;
                        i += part;
                    }
                    count -= n;
                }
                if (n == 0) break;
                for (size_t i = 0; i + 1 < n; i += 2) { int v = abs((int)*(int16_t*)(bufs[next].data() + i)); if (v > peak) peak = v; }
                XAUDIO2_BUFFER b{};
                b.AudioBytes = (UINT32)n;
                b.pAudioData = bufs[next].data();
                b.pContext = (void*)(intptr_t)n;
                inVoice += (long)n;
                if (FAILED(voice->SubmitSourceBuffer(&b))) { inVoice -= (long)n; break; }
                next = (next + 1) % NBUF;
                queued++;
            }
        }
        Sleep(4);
        if (GetTickCount() - lastLog > 10000) {
            lastLog = GetTickCount();
            Log("sound: heard %lld bytes, peak %d, queued %ld", (long long)played, peak, (long)count + inVoice);
            peak = 0;
        }
    }
}

void Close() {
    alive = false;
    if (feeder.joinable()) feeder.join();
    if (voice) { voice->Stop(); voice->FlushSourceBuffers(); voice->DestroyVoice(); voice = nullptr; }
    running = false;
    std::lock_guard<std::mutex> g(mu);
    head = count = 0;
    inVoice = 0;
}
}

static jint JNICALL SndOpen(JNIEnv*, jclass, jint rate, jint ch, jint bytes) {
    using namespace snd;
    Close();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HRESULT hr = S_OK;
    if (!xa) {
        hr = XAudio2Create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR);
        if (SUCCEEDED(hr)) hr = xa->CreateMasteringVoice(&master);
        if (FAILED(hr)) { Log("sound: XAudio2 start failed 0x%08lx", (unsigned long)hr); if (xa) { xa->Release(); xa = nullptr; } return 0; }
    }
    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = (WORD)ch;
    wf.nSamplesPerSec = (DWORD)rate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = (WORD)(ch * 2);
    wf.nAvgBytesPerSec = rate * wf.nBlockAlign;
    hr = xa->CreateSourceVoice(&voice, &wf, 0, XAUDIO2_DEFAULT_FREQ_RATIO, &cb);
    if (FAILED(hr)) { Log("sound: source voice failed 0x%08lx", (unsigned long)hr); voice = nullptr; return 0; }
    {
        std::lock_guard<std::mutex> g(mu);
        ring.assign((size_t)bytes, 0);
        head = count = 0;
    }
    frame = wf.nBlockAlign;
    chunk = (size_t)(rate / 100) * wf.nBlockAlign;   // 10 ms per XAudio2 buffer
    for (auto& b : bufs) b.assign(chunk, 0);
    played = 0;
    inVoice = 0;
    voice->Start();
    alive = true;
    feeder = std::thread(Feed);
    Log("sound: open %d Hz, %d ch, buffer %d bytes", rate, ch, bytes);
    return 1;
}

static jint JNICALL SndWrite(JNIEnv* env, jclass, jbyteArray a, jint off, jint len) {
    using namespace snd;
    std::lock_guard<std::mutex> g(mu);
    size_t cap = ring.size();
    if (!cap) return 0;
    long used = (long)count + inVoice;
    long room = (long)cap - used;
    if (room <= 0) return 0;
    size_t n = (std::min)((size_t)len, (size_t)room);
    n -= n % snd::frame;      // whole frames only
    size_t tail = (head + count) % cap;
    for (size_t i = 0; i < n;) {
        size_t part = (std::min)(n - i, cap - tail);
        env->GetByteArrayRegion(a, off + (jint)i, (jint)part, (jbyte*)ring.data() + tail);
        tail = (tail + part) % cap;
        i += part;
    }
    count += n;
    return (jint)n;
}

static jint JNICALL SndQueued(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> g(snd::mu);
    return (jint)((long)snd::count + snd::inVoice);
}
static jlong JNICALL SndPlayed(JNIEnv*, jclass) { return (jlong)snd::played; }
static void JNICALL SndRun(JNIEnv*, jclass, jboolean run) {
    snd::running = run != 0;
    if (snd::voice) { if (run) snd::voice->Start(); else snd::voice->Stop(); }
}
static void JNICALL SndFlush(JNIEnv*, jclass) {
    { std::lock_guard<std::mutex> g(snd::mu); snd::head = snd::count = 0; }
    if (snd::voice) snd::voice->FlushSourceBuffers();
}
static void JNICALL SndClose(JNIEnv*, jclass) { snd::Close(); Log("sound: closed"); }

static void RegisterSound(JNIEnv* env) {
    jclass c = env->FindClass("com/sun/media/sound/XboxAudio");
    if (!c) { Log("sound: XboxAudio class not found"); env->ExceptionClear(); return; }
    JNINativeMethod m[] = {
        {const_cast<char*>("nOpen"), const_cast<char*>("(III)I"), (void*)SndOpen},
        {const_cast<char*>("nWrite"), const_cast<char*>("([BII)I"), (void*)SndWrite},
        {const_cast<char*>("nQueued"), const_cast<char*>("()I"), (void*)SndQueued},
        {const_cast<char*>("nPlayed"), const_cast<char*>("()J"), (void*)SndPlayed},
        {const_cast<char*>("nRun"), const_cast<char*>("(Z)V"), (void*)SndRun},
        {const_cast<char*>("nFlush"), const_cast<char*>("()V"), (void*)SndFlush},
        {const_cast<char*>("nClose"), const_cast<char*>("()V"), (void*)SndClose},
    };
    if (env->RegisterNatives(c, m, 7) != 0) { Log("sound: RegisterNatives failed"); env->ExceptionDescribe(); }
}

void RunJava() {
    std::wstring pkg = winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path().c_str();
    std::wstring jre = pkg + L"\\jre";
    std::wstring own = OwnFiles(pkg);   // probe.jar, the patches, xbox.security
    std::wstring tmp = g_local + L"\\tmp";
    CreateDirectoryW(tmp.c_str(), nullptr);
    Log("package: %s", Narrow(pkg).c_str());
    Log("local:   %s", Narrow(g_local).c_str());

    std::wstring path = jre + L"\\bin;" + jre + L"\\bin\\server;" + pkg;
    SetEnvironmentVariableW(L"PATH", path.c_str());
    SetEnvironmentVariableW(L"JAVA_HOME", jre.c_str());

    LoadPkg(L"jre\\bin\\vcruntime140.dll");
    LoadPkg(L"jre\\bin\\vcruntime140_1.dll");
    LoadPkg(L"jre\\bin\\msvcp140.dll");
    LoadPkg(L"jre\\bin\\jli.dll");
    HMODULE jvm = LoadPkg(L"jre\\bin\\server\\jvm.dll");
    if (!jvm) return;
    auto create = reinterpret_cast<CreateVm>(GetProcAddress(jvm, "JNI_CreateJavaVM"));
    if (!create) { Log("no JNI_CreateJavaVM"); return; }

    std::vector<std::string> opts = {
        "-Xmx1G",
        "-Xss2m",
        "-XX:+PerfDisableSharedMem",
        "-XX:ErrorFile=" + Fwd(g_local) + "/hs_err_%p.log",
        "-Djava.home=" + Fwd(jre),
        // (a jar also gets FreeJ2ME-Plus, app\freej2me_plus.jar: the shell starts it for a phone game, 12-08)
        "-Djava.class.path=" + Fwd(own) + "/probe.jar;" + (g_jar.empty() ? Fwd(pkg) + "/app/RuneLite.jar" : Fwd(g_jar) + ";" + Fwd(pkg) + "/app/freej2me_plus.jar"),
        "-Djava.io.tmpdir=" + Fwd(tmp),
        "-Duser.home=" + Fwd(g_local),
        // a jar finds its files next to it; a phone game's settings and saves (FreeJ2ME's config, rms folders) stay in the app
        "-Duser.dir=" + (g_jar.empty() ? Fwd(g_local) : g_j2me ? Fwd(g_local) + "/j2me" : Fwd(g_jar.substr(0, g_jar.find_last_of(L"\/")))),
        "-Djava.security.properties=" + Fwd(own) + "/xbox.security",
        "-Dprobe.dir=" + Fwd(g_local),
        // AWT: our PlatformGraphicsInfo (in desktop-patch.jar) hands out Caciocavallo's toolkit/screen
        "--patch-module=java.desktop=" + Fwd(own) + "/desktop-patch.jar",
        "--patch-module=java.base=" + Fwd(own) + "/base-patch.jar",   // temp files on Xbox drives
        "--add-exports=java.desktop/com.github.caciocavallosilano.cacio.ctc=ALL-UNNAMED",
        "--add-exports=java.desktop/com.github.caciocavallosilano.cacio.peer=ALL-UNNAMED",
        "--add-exports=java.desktop/com.github.caciocavallosilano.cacio.peer.managed=ALL-UNNAMED",
        "--add-reads=java.desktop=java.logging",
        "-Djava.awt.headless=false",
        "-Dcacio.managed.screensize=1280x720",
        "-Dswing.defaultlaf=javax.swing.plaf.metal.MetalLookAndFeel",
        "-Dsun.java2d.noddraw=true",
        "-Dsun.java2d.d3d=false",
        "-Djava.security.manager=allow",
        "-Dflatlaf.useNativeLibrary=false",
        "-XX:+DisableAttachMechanism",
        "-Dxbox.audio=true",
        // reflection access used by Shell's debug dump (-Dshell.dump=true)
        "--add-opens=java.desktop/java.awt=ALL-UNNAMED",
        "--add-opens=java.desktop/com.github.caciocavallosilano.cacio.peer=ALL-UNNAMED",
        "--add-opens=java.desktop/com.github.caciocavallosilano.cacio.peer.managed=ALL-UNNAMED",
    };
    if (g_jar.empty()) {
        // RuneLite: same JVM (no second process on Xbox), no GPU plugin, no FlatLaf/rlicn Windows helpers
        opts.push_back("-Dshell.args=--launch-mode=REFLECT --debug --safe-mode");
        opts.push_back("-Dshell.runelite=true");
    } else {
        opts.push_back("-Dshell.jar=" + Fwd(g_jar));
        if (g_j2me) {
            CreateDirectoryW((g_local + L"\\j2me").c_str(), nullptr);
            // FreeJ2ME writes its freej2me_system, config and rms folders by relative paths: those open from the
            // current folder (the read-only package folder until now), not from user.dir
            if (!SetCurrentDirectoryW((g_local + L"\\j2me").c_str())) Log("j2me: current folder not set (%lu)", GetLastError());
            opts.push_back("-Dshell.j2me=true");
            // FreeJ2ME restarts itself unless file.encoding is what the game needs (no second process on Xbox):
            // a Japanese DoJa / i-mode game (GAME.jar with GAME.jam beside it, 12-13) needs Shift_JIS, a J2ME game ISO_8859_1
            std::wstring jam = g_jar;
            size_t dot = jam.find_last_of(L'.');
            bool doja = false;
            if (dot != std::wstring::npos && dot > jam.find_last_of(L"\\/")) {
                jam = jam.substr(0, dot) + L".jam";
                DWORD at = GetFileAttributesW(jam.c_str());
                doja = at != INVALID_FILE_ATTRIBUTES && !(at & FILE_ATTRIBUTE_DIRECTORY);
            }
            Log("j2me: %s", doja ? "DoJa game (.jam found): Shift_JIS" : "J2ME game");
            opts.push_back(doja ? "-Dfile.encoding=Shift_JIS" : "-Dfile.encoding=ISO_8859_1");
        }
    }
    std::vector<JavaVMOption> vo;
    for (auto& o : opts) { vo.push_back({const_cast<char*>(o.c_str()), nullptr}); Log("opt %s", o.c_str()); }
    vo.push_back({const_cast<char*>("vfprintf"), (void*)JvmPrintf});
    vo.push_back({const_cast<char*>("exit"), (void*)JvmExit});
    vo.push_back({const_cast<char*>("abort"), (void*)JvmAbort});

    JavaVMInitArgs args{};
    args.version = JNI_VERSION_10;
    args.nOptions = (jint)vo.size();
    args.options = vo.data();
    args.ignoreUnrecognized = JNI_FALSE;

    JavaVM* vm = nullptr;
    JNIEnv* env = nullptr;
    DWORD t0 = GetTickCount();
    jint r = create(&vm, (void**)&env, &args);
    Log("JNI_CreateJavaVM -> %d in %lu ms", r, GetTickCount() - t0);
    if (r != JNI_OK) return;

    jclass cls = env->FindClass("Shell");
    if (!cls) { Log("Shell class not found"); env->ExceptionDescribe(); return; }
    JNINativeMethod nm[2] = {
        {const_cast<char*>("present"), const_cast<char*>("([III)V"), (void*)NativePresent},
        {const_cast<char*>("input"), const_cast<char*>("([I)I"), (void*)NativeInput},
    };
    if (env->RegisterNatives(cls, nm, 2) != 0) { Log("RegisterNatives failed"); env->ExceptionDescribe(); }
    RegisterSound(env);
    jmethodID mainId = env->GetStaticMethodID(cls, "main", "([Ljava/lang/String;)V");
    jobjectArray a = env->NewObjectArray(0, env->FindClass("java/lang/String"), nullptr);
    env->CallStaticVoidMethod(cls, mainId, a);
    if (env->ExceptionCheck()) { Log("Probe.main threw"); env->ExceptionDescribe(); }
    Log("Probe.main returned after %lu ms", GetTickCount() - t0);
}


// ---- the sign-in page: the console's WebView2 (Edge), as Game Vault · Web uses it ----
// Jagex's pages sit behind a browser check that the console's own sign-in window (WebAuthenticationBroker) can't
// pass ("We can't connect to the service you need right now", 12-07). The page shows full screen on the TV; the
// pad works it like a mouse; where the page sends its answer (Jagex's launcher link or http://localhost) is caught
// here and never loaded.
namespace web {
using namespace winrt::Microsoft::Web::WebView2::Core;
namespace WUC = winrt::Windows::UI::Composition;

CoreWebView2Environment g_env{nullptr};
CoreWebView2Controller g_ctl{nullptr};
CoreWebView2CompositionController g_cc{nullptr};
WUC::ShapeVisual g_arrow{nullptr};   // the pointer, drawn above the page   // mouse input goes in here, as a real mouse would
CoreWebView2 g_view{nullptr};
WUC::ContainerVisual g_root{nullptr};   // the browser draws in here
WUC::ContainerVisual g_outer{nullptr};  // the browser layer, then the arrow above it
std::atomic<bool> g_on{false};
std::wstring g_answer;
winrt::handle g_done{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
const float kZoom = 1.5f;   // the page is made for a desk monitor: bigger on a TV
float g_cx = -1, g_cy = -1; // pointer, in the browser view's own units (its Bounds)
bool g_click = false;
uint32_t g_btnWas = 0;
ULONGLONG g_scrollAt = 0;

bool Active() { return g_on; }

// pointer + help line, top page only (the browser check's own frame runs untouched, or the check fails)
const wchar_t kInject[] = LR"JS((function () {
  if (window !== window.top || location.hostname === "challenges.cloudflare.com" || window.__gvSign) return;
  window.__gvSign = true;
  const host = window.chrome && window.chrome.webview;
  if (!host) return;
  // the pointer itself is drawn by the app above the page (a page's own top layer could hide a page-drawn one)
  let help = null;
  function add() {
    const root = document.body || document.documentElement;
    if (!root) return false;
    if (!help) {
      help = document.createElement("div");
      help.textContent = "Left Stick Pointer  \u00b7  A Select  \u00b7  View Keyboard  \u00b7  B Back  \u00b7  Hold View + Menu to Quit";
      help.style.cssText = "position:fixed;left:50%;bottom:24px;transform:translateX(-50%);padding:10px 22px;" +
        "border-radius:22px;background:rgba(12,12,16,.86);color:#f2f2f2;font:600 15px Segoe UI,Arial,sans-serif;" +
        "letter-spacing:.2px;z-index:2147483646;pointer-events:none;white-space:nowrap";
      root.appendChild(help);
      // beta notice (owner 12-07: warn players it is a beta and that how Jagex sees Xbox Dev Mode is not known)
      const beta = document.createElement("div");
      beta.textContent = "Beta  \u00b7  Not made or approved by Jagex  \u00b7  How Jagex sees play from Xbox Dev Mode is not known. Play at your own risk.";
      beta.style.cssText = "position:fixed;left:50%;top:16px;transform:translateX(-50%);padding:8px 20px;" +
        "border-radius:18px;background:rgba(120,72,0,.92);color:#fff4dc;font:600 14px Segoe UI,Arial,sans-serif;" +
        "letter-spacing:.2px;z-index:2147483646;pointer-events:none;white-space:nowrap";
      root.appendChild(beta);
    }
    return true;
  }
  document.addEventListener("DOMContentLoaded", add);

  // the Xbox keyboard (12-08). While it is up the app owns the box: the page's own typing is blocked (it put letters
  // in twice) and the box is set to exactly what the keyboard shows. One-letter code boxes are filled in a row.
  let el = null, row = null, note = null, noteTimer = 0, skipUntil = 0;
  function textBox(e) {
    if (!e || e.disabled) return false;
    if (e.tagName === "TEXTAREA") return true;
    return e.tagName === "INPUT" && !/^(button|submit|reset|checkbox|radio|hidden|file|image|range|color)$/i.test(e.type);
  }
  function put(e, v) {
    const proto = e.tagName === "TEXTAREA" ? HTMLTextAreaElement.prototype : HTMLInputElement.prototype;
    Object.getOwnPropertyDescriptor(proto, "value").set.call(e, v);
    e.dispatchEvent(new InputEvent("input", { bubbles: true, inputType: "insertText", data: v }));
  }
  function guard(ev) {   // only real key presses and typing are stopped, never the app's own changes
    if (!el || !ev.isTrusted) return;
    if (ev.type === "beforeinput" || ev.key === "Backspace" || ev.key === "Delete" || (ev.key && ev.key.length === 1)) {
      ev.preventDefault();
      ev.stopImmediatePropagation();
    }
  }
  ["keydown", "keypress", "beforeinput"].forEach(t => window.addEventListener(t, guard, true));
  // the Xbox keyboard sends each letter twice (as text and as a key press, 12-08): the same change again within a
  // few milliseconds is dropped. A person pressing the same key twice is far slower than that.
  // In the one-letter code boxes the letter comes once as "composition" text, the page jumps to the next box, and
  // the same letter then lands there as plain text ~110 ms later (12-08 log): that second copy is dropped too.
  let lastKind = "", lastAt = 0, compData = null, compBox = null, compAt = 0;
  window.addEventListener("beforeinput", ev => {
    if (!ev.isTrusted || el) return;
    const kind = ev.inputType + "|" + (ev.data || ""), now = performance.now(), gap = Math.round(now - lastAt);
    let drop = kind === lastKind && gap < 60;
    if (!drop && ev.inputType === "insertText" && compData !== null && ev.data === compData &&
        ev.target !== compBox && now - compAt < 500) drop = true;
    if (ev.inputType === "insertCompositionText") { compData = ev.data; compBox = ev.target; compAt = now; }
    else if (ev.inputType === "insertText") compData = null;
    if (drop) { ev.preventDefault(); ev.stopImmediatePropagation(); compData = null; }
    else { lastKind = kind; lastAt = now; }
    host.postMessage("t:" + ev.inputType + " " + gap + "ms" + (drop ? " dropped" : ""));   // never the letters
  }, true);
  window.__gvKb = {
    open() {
      const a = document.activeElement;
      if (a && a.tagName === "IFRAME") return "F";
      if (!textBox(a)) return "";
      el = a; row = null;
      if (a.maxLength === 1) {
        const box = a.closest("form") || (a.parentElement && a.parentElement.parentElement) || document.body;
        const all = Array.from(box.querySelectorAll("input")).filter(e => textBox(e) && e.maxLength === 1);
        if (all.length > 1) row = all.slice(all.indexOf(a));
      }
      el.scrollIntoView({ block: "center" });
      return (el.type === "password" ? "P" : "T") + (row ? row.map(e => e.value).join("") : el.value);
    },
    set(t) {
      if (!el) return;
      t = String(t).replace(/[\r\n]/g, "");
      if (row) row.forEach((e, i) => { const c = t[i] || ""; if (e.value !== c) put(e, c); });
      else if (el.value !== t) put(el, t);
    },
    done() {
      if (!el) return;
      const t = row ? row.map(e => e.value).join("") : el.value;
      const last = row ? row[Math.min(Math.max(t.length - 1, 0), row.length - 1)] : el;
      (row || [el]).forEach(e => e.dispatchEvent(new Event("change", { bubbles: true })));
      el = null; row = null; skipUntil = Date.now() + 800;   // handing the box back must not open the keyboard again
      try { last.focus(); } catch (e) {}
    },
    fit() {
      const a = el || document.activeElement;
      if (a && a !== document.body && a.scrollIntoView) a.scrollIntoView({ block: "center" });
    },
    say(msg) {
      const root = document.body || document.documentElement;
      if (!root) return;
      if (!note) {
        note = document.createElement("div");
        note.style.cssText = "position:fixed;left:50%;top:40%;transform:translateX(-50%);padding:14px 28px;" +
          "border-radius:22px;background:rgba(12,12,16,.92);color:#fff;font:600 18px Segoe UI,Arial,sans-serif;" +
          "z-index:2147483647;pointer-events:none;white-space:nowrap";
      }
      note.textContent = msg;
      root.appendChild(note);
      clearTimeout(noteTimer);
      noteTimer = setTimeout(() => note.remove(), 2500);
    }
  };
})();)JS";

std::wstring Json(std::wstring const& t) {   // a JSON string, quotes included
    std::wstring o = L"\"";
    for (wchar_t c : t) {
        if (c == L'"' || c == L'\\') { o += L'\\'; o += c; }
        else if (c < 32) { wchar_t b[8]; swprintf(b, 8, L"\\u%04x", (unsigned)c); o += b; }
        else o += c;
    }
    return o + L"\"";
}

void Cdp(const wchar_t* method, std::wstring const& json) {
    try { if (g_view) g_view.CallDevToolsProtocolMethodAsync(method, json); } catch (...) {}
}

void Key(const wchar_t* key, int vk, bool text) {
    wchar_t j[256];
    swprintf(j, 256, L"{\"type\":\"%s\",\"key\":\"%s\",\"code\":\"%s\",\"windowsVirtualKeyCode\":%d,\"nativeVirtualKeyCode\":%d%s}",
             text ? L"keyDown" : L"rawKeyDown", key, key, vk, vk, text ? L",\"text\":\"\\r\"" : L"");
    Cdp(L"Input.dispatchKeyEvent", j);
    swprintf(j, 256, L"{\"type\":\"keyUp\",\"key\":\"%s\",\"code\":\"%s\",\"windowsVirtualKeyCode\":%d,\"nativeVirtualKeyCode\":%d}",
             key, key, vk, vk);
    Cdp(L"Input.dispatchKeyEvent", j);
}

std::atomic<bool> g_owned{false};   // the keyboard is up and the app owns the page's box (see __gvKb in kInject)
bool Controlled() { return g_owned; }

void Script(std::wstring const& js) {
    try { if (g_view) g_view.ExecuteScriptAsync(winrt::hstring(js)); } catch (...) {}
}

// View on the page: which box is picked? Then the keyboard opens on it, with what is already typed there
winrt::fire_and_forget AskKeyboard() {   // UI thread
    static bool asking = false;
    if (!g_view || asking || g_owned) co_return;
    asking = true;
    std::wstring got;
    try {
        auto r = co_await g_view.ExecuteScriptAsync(L"window.__gvKb ? window.__gvKb.open() : 'F'");
        auto v = winrt::Windows::Data::Json::JsonValue::Parse(r);
        if (v.ValueType() == winrt::Windows::Data::Json::JsonValueType::String) got = v.GetString().c_str();
    } catch (...) { got = L"F"; }
    co_await winrt::resume_foreground(g_disp);
    asking = false;
    if (!g_view || (g_kbOpen && got.empty())) co_return;
    if (got.empty()) {   // nothing to type into yet
        Log("keyboard: no box picked");
        Script(L"window.__gvKb && window.__gvKb.say('Select a box with A first, then press View')");
        co_return;
    }
    // "F": the box is inside a frame the app cannot reach: the page types on its own, as before
    g_owned = got[0] != L'F';
    Log("keyboard: %s", got[0] == L'F' ? "page types itself" : got[0] == L'P' ? "password box" : "text box");   // never the text
    OpenKeyboard(g_owned ? got.substr(1) : L"", got[0] == L'P');
}

void SetText(std::wstring const& text) { Script(L"window.__gvKb && window.__gvKb.set(" + Json(text) + L")"); }

// Enter on the keyboard: the box is handed back to the page first, then Enter goes to it
winrt::fire_and_forget Enter() {
    if (!g_view) co_return;
    if (g_owned.exchange(false)) {
        try { co_await g_view.ExecuteScriptAsync(L"window.__gvKb && window.__gvKb.done()"); } catch (...) {}
        co_await winrt::resume_foreground(g_disp);
    }
    Key(L"Enter", 13, true);
}

void KeyboardClosed() {   // closed without Enter (B on the keyboard)
    if (g_owned.exchange(false)) Script(L"window.__gvKb && window.__gvKb.done()");
}

// the keyboard covers `covered` (window units) at the bottom: the page shrinks to the rest, at normal size so
// more of it fits, and the picked box is brought into view. 0 = full screen and TV size again
void Fit(float covered) {
    if (!g_ctl) return;
    try {
        auto b = CoreWindow::GetForCurrentThread().Bounds();
        float h = (std::max)(b.Height - (std::max)(covered, 0.0f), 200.0f);
        g_ctl.Bounds({0, 0, b.Width, h});
        g_ctl.ZoomFactor(covered > 0 ? 1.0f : kZoom);
        Log("sign-in page: %s", covered > 0 ? "moved above the keyboard" : "full screen");
        Script(L"setTimeout(function () { window.__gvKb && window.__gvKb.fit(); }, 60)");
    } catch (...) {}
}

// the pointer through WebView2's own mouse input (not DevTools: Jagex's guard blocked the page that way, 12-07)
void Mouse(CoreWebView2MouseEventKind kind, int wheel = 0) {
    if (!g_cc) return;
    auto keys = g_click ? CoreWebView2MouseEventVirtualKeys::LeftButton : CoreWebView2MouseEventVirtualKeys::None;
    try { g_cc.SendMouseInput(kind, keys, (uint32_t)wheel, {g_cx, g_cy}); } catch (...) {}
}

void ShowPointer() {
    if (!g_arrow || g_cx < 0) return;
    try {
        g_arrow.Offset({g_cx, g_cy, 0.0f});
        g_arrow.IsVisible(true);
    } catch (...) {}
}

// the arrow's outline for the composition shape (Direct2D path, tip at 0,0)
struct ArrowShape : winrt::implements<ArrowShape, winrt::Windows::Graphics::IGeometrySource2D,
                                      ABI::Windows::Graphics::IGeometrySource2DInterop> {
    static winrt::com_ptr<ID2D1Geometry> Make(ID2D1Factory* f) {
        winrt::com_ptr<ID2D1PathGeometry> g;
        winrt::check_hresult(f->CreatePathGeometry(g.put()));
        winrt::com_ptr<ID2D1GeometrySink> k;
        winrt::check_hresult(g->Open(k.put()));
        const D2D1_POINT_2F p[] = {{0, 0}, {0, 25}, {6.5f, 19.5f}, {10.5f, 29}, {15, 27}, {11, 17.5f}, {18.5f, 17.5f}};
        k->BeginFigure(p[0], D2D1_FIGURE_BEGIN_FILLED);
        k->AddLines(p + 1, 6);
        k->EndFigure(D2D1_FIGURE_END_CLOSED);
        winrt::check_hresult(k->Close());
        return g.as<ID2D1Geometry>();
    }
    HRESULT __stdcall GetGeometry(ID2D1Geometry** out) noexcept override {
        try {
            winrt::com_ptr<ID2D1Factory> f;
            winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr, f.put_void()));
            *out = Make(f.get()).detach();
            return S_OK;
        } catch (...) { return E_FAIL; }
    }
    HRESULT __stdcall TryGetGeometryUsingFactory(ID2D1Factory* f, ID2D1Geometry** out) noexcept override {
        try { *out = Make(f).detach(); return S_OK; } catch (...) { return E_FAIL; }
    }
};

void MakeArrow() {
    try {
        WUC::CompositionPath path(winrt::make<ArrowShape>());
        auto shape = g_comp.CreateSpriteShape(g_comp.CreatePathGeometry(path));
        shape.FillBrush(g_comp.CreateColorBrush({255, 255, 255, 255}));
        shape.StrokeBrush(g_comp.CreateColorBrush({255, 16, 16, 16}));
        shape.StrokeThickness(1.6f);
        g_arrow = g_comp.CreateShapeVisual();
        g_arrow.Size({22.0f, 32.0f});
        g_arrow.Scale({1.35f, 1.35f, 1.0f});   // TV size
        g_arrow.Shapes().Append(shape);
        g_arrow.IsVisible(false);
        g_outer.Children().InsertAtTop(g_arrow);
    } catch (winrt::hresult_error const& e) {
        Log("sign-in page: pointer not drawn 0x%08lx", (unsigned long)e.code());
        g_arrow = nullptr;
    }
}

// the page's answer: Jagex's launcher link (https://secure.runescape.com/m=weblogin/launcher-redirect?code=..,
// or jagex:code=..,state=..) or http://localhost#code=..&id_token=..; never loaded
bool Catch(std::wstring const& u) {
    static const wchar_t kLauncher[] = L"https://secure.runescape.com/m=weblogin/launcher-redirect";
    std::wstring got;
    if (u.rfind(kLauncher, 0) == 0 || u.rfind(L"http://localhost", 0) == 0) got = u;
    else if (_wcsnicmp(u.c_str(), L"jagex:", 6) == 0) {
        got = L"jagex:?" + u.substr(6);
        for (auto& c : got) if (c == L',') c = L'&';
    } else return false;
    g_answer = got;
    SetEvent(g_done.get());
    return true;
}

winrt::Windows::Foundation::IAsyncAction Start() {   // UI thread
    using winrt::Windows::UI::ViewManagement::ApplicationViewScaling;
    ApplicationViewScaling::TrySetDisableLayoutScaling(true);
    auto win = CoreWindow::GetForCurrentThread();
    g_env = co_await CoreWebView2Environment::CreateAsync();
    Log("sign-in page: WebView2 %s", Narrow(g_env.BrowserVersionString().c_str()).c_str());
    if (!g_comp) g_comp = WUC::Compositor();
    g_target = g_comp.CreateTargetForCurrentView();
    g_root = g_comp.CreateContainerVisual();
    g_root.RelativeSizeAdjustment({1.0f, 1.0f});
    g_outer = g_comp.CreateContainerVisual();
    g_outer.RelativeSizeAdjustment({1.0f, 1.0f});
    g_outer.Children().InsertAtTop(g_root);
    g_target.Root(g_outer);
    auto cc = co_await g_env.CreateCoreWebView2CompositionControllerAsync(CoreWebView2ControllerWindowReference::CreateFromCoreWindow(win));
    cc.RootVisualTarget(g_root);
    MakeArrow();
    g_cc = cc;
    g_ctl = cc;
    auto b = win.Bounds();
    g_ctl.Bounds({0, 0, b.Width, b.Height});
    g_ctl.ZoomFactor(kZoom);
    g_ctl.IsVisible(true);
    g_view = g_ctl.CoreWebView2();
    // a fresh start each time: no old cookies from a blocked or half-done try
    try { co_await g_view.Profile().ClearBrowsingDataAsync(); } catch (...) { Log("sign-in page: could not clear old data"); }
    auto st = g_view.Settings();
    st.AreDefaultContextMenusEnabled(false);
    st.IsStatusBarEnabled(false);
    st.IsZoomControlEnabled(false);
    st.AreDefaultScriptDialogsEnabled(false);
    g_view.ScriptDialogOpening([](auto&&, CoreWebView2ScriptDialogOpeningEventArgs const& a) { a.Accept(); });
    g_view.PermissionRequested([](auto&&, CoreWebView2PermissionRequestedEventArgs const& a) {
        a.State(CoreWebView2PermissionState::Deny);
    });
    g_view.DownloadStarting([](auto&&, CoreWebView2DownloadStartingEventArgs const& a) { a.Cancel(true); });
    g_view.NavigationStarting([](auto&&, CoreWebView2NavigationStartingEventArgs const& a) {
        std::wstring u = a.Uri().c_str();
        if (Catch(u)) { a.Cancel(true); return; }
        if (_wcsnicmp(u.c_str(), L"https://", 8) != 0 && _wcsicmp(u.c_str(), L"about:blank") != 0) {
            Log("sign-in page: refused a non-web link");
            a.Cancel(true);
        }
    });
    g_view.FrameNavigationStarting([](auto&&, CoreWebView2NavigationStartingEventArgs const& a) {
        std::wstring u = a.Uri().c_str();
        if (Catch(u)) { a.Cancel(true); return; }
        if (_wcsnicmp(u.c_str(), L"https://", 8) != 0 && _wcsnicmp(u.c_str(), L"about:", 6) != 0 &&
            _wcsnicmp(u.c_str(), L"blob:", 5) != 0 && _wcsnicmp(u.c_str(), L"data:", 5) != 0)
            a.Cancel(true);
    });
    g_view.NewWindowRequested([](auto&&, CoreWebView2NewWindowRequestedEventArgs const& a) {
        a.Handled(true);   // one window: a page's new window opens here
        std::wstring u = a.Uri().c_str();
        if (!Catch(u) && _wcsnicmp(u.c_str(), L"https://", 8) == 0) g_view.Navigate(a.Uri());
    });
    g_view.NavigationCompleted([](auto&&, CoreWebView2NavigationCompletedEventArgs const& a) {
        // the host only: no paths or queries (they carry sign-in data)
        std::wstring src = g_view.Source().c_str();
        size_t h = src.find(L"://");
        std::wstring hostOnly = h == std::wstring::npos ? L"" : src.substr(h + 3, src.find_first_of(L"/?#", h + 3) - h - 3);
        Log("sign-in page: %s %s (%d)", a.IsSuccess() ? "loaded" : "failed", Narrow(hostOnly).c_str(), (int)a.WebErrorStatus());
        if (g_ctl) g_ctl.MoveFocus(CoreWebView2MoveFocusReason::Programmatic);
        if (g_cx >= 0) ShowPointer();
    });
    g_view.ProcessFailed([](auto&&, CoreWebView2ProcessFailedEventArgs const& a) {
        Log("sign-in page: browser process failed %d", (int)a.ProcessFailedKind());
    });
    g_view.WebMessageReceived([](auto&&, CoreWebView2WebMessageReceivedEventArgs const& a) {
        std::wstring m;
        try { m = a.TryGetWebMessageAsString().c_str(); } catch (...) {}
        if (m.rfind(L"t:", 0) == 0) Log("page typing: %s", Narrow(m.substr(2)).c_str());   // kind + timing only
    });
    HookPane();
    co_await g_view.AddScriptToExecuteOnDocumentCreatedAsync(kInject);
    g_on = true;
}

// open url and wait for the page's answer (any thread; the player takes as long as they need)
winrt::Windows::Foundation::IAsyncOperation<winrt::hstring> Open(std::wstring url) {
    co_await winrt::resume_foreground(g_disp);
    if (!g_view) co_await Start();
    ResetEvent(g_done.get());
    g_answer.clear();
    g_view.Navigate(winrt::hstring(url));
    co_await winrt::resume_on_signal(g_done.get());
    co_await winrt::resume_foreground(g_disp);
    co_return winrt::hstring(g_answer);
}

void Close() {   // UI thread
    g_on = false;
    Log("sign-in page: closing");
    if (g_ctl) { try { g_ctl.Close(); } catch (...) {} }
    g_view = nullptr;
    g_ctl = nullptr;
    g_cc = nullptr;
    g_arrow = nullptr;
    g_env = nullptr;
    if (g_target) g_target.Root(nullptr);
    g_root = nullptr;
    g_outer = nullptr;
    g_target = nullptr;
    Log("sign-in page: closed");
}

// the pad while the page is up (UI thread, from Run's loop): left stick pointer, A / RT click, B back,
// right stick scroll, View keyboard
void Pad() {
    if (!g_view) return;
    auto pads = Gamepad::Gamepads();
    if (pads.Size() == 0) return;
    auto r = pads.GetAt(0).GetCurrentReading();
    uint32_t b = (uint32_t)r.Buttons;
    // Game Vault 12-07 (bizzle6791 10-28: one combo back to Game Vault in every emulator): Menu + LB + RB, 2 s
    {
        static ULONGLONG quickSinceB = 0;
        const uint32_t q = (uint32_t)(GamepadButtons::Menu | GamepadButtons::LeftShoulder | GamepadButtons::RightShoulder);
        const uint32_t bb = b;
        if ((bb & q) == q && !(bb & (uint32_t)GamepadButtons::View)) {
            if (!quickSinceB) quickSinceB = GetTickCount64();
            else if (GetTickCount64() - quickSinceB > 2000) { quickSinceB = 0; RequestExit(); }
        } else quickSinceB = 0;
    }
    bool view = b & (uint32_t)GamepadButtons::View, menu = b & (uint32_t)GamepadButtons::Menu;
    static ULONGLONG viewSince = 0, comboSince = 0;
    static bool spoiled = false;
    bool viewWas = g_btnWas & (uint32_t)GamepadButtons::View;
    if (view && !viewWas) { viewSince = GetTickCount64(); spoiled = false; }
    if (view && menu) {
        spoiled = true;
        if (!comboSince) comboSince = GetTickCount64();
        else if (GetTickCount64() - comboSince > 1500) { comboSince = 0; RequestExit(); }
        g_btnWas = b;
        return;
    }
    comboSince = 0;
    if (!view && viewWas && !spoiled && !g_kbOpen && GetTickCount64() - viewSince < 1000) ShowKeyboard();
    if (g_kbOpen) { g_btnWas = b; return; }
    auto bounds = CoreWindow::GetForCurrentThread().Bounds();
    float w = bounds.Width, h = bounds.Height;
    if (g_cx < 0) { g_cx = w / 2; g_cy = h / 2; ShowPointer(); }
    double x = r.LeftThumbstickX, y = r.LeftThumbstickY, m = std::sqrt(x * x + y * y);
    if (m > 0.18) {
        double k = (m - 0.18) / 0.82, speed = 2.0 + 16.0 * k * k;
        g_cx = std::clamp((float)(g_cx + x / m * speed * k), 0.0f, w - 1);
        g_cy = std::clamp((float)(g_cy - y / m * speed * k), 0.0f, h - 1);
        Mouse(CoreWebView2MouseEventKind::Move);
        ShowPointer();
    }
    bool click = (b & (uint32_t)GamepadButtons::A) || r.RightTrigger > 0.5;
    if (click != g_click) { g_click = click; Mouse(click ? CoreWebView2MouseEventKind::LeftButtonDown : CoreWebView2MouseEventKind::LeftButtonUp); ShowPointer(); }
    uint32_t pressed = b & ~g_btnWas;
    if (pressed & (uint32_t)GamepadButtons::B) { try { if (g_view.CanGoBack()) g_view.GoBack(); } catch (...) {} }
    double sy = r.RightThumbstickY;
    if (std::fabs(sy) > 0.2 && GetTickCount64() - g_scrollAt > 30) { g_scrollAt = GetTickCount64(); Mouse(CoreWebView2MouseEventKind::Wheel, (int)(sy * 60)); }
    g_btnWas = b;
}
}

// ---- Jagex Account sign-in on the console (Old School RuneScape only) ----
// The Jagex Launcher signs in with OAuth and hands RuneLite a game session (JX_SESSION_ID, JX_CHARACTER_ID,
// JX_DISPLAY_NAME). We do the same steps, as the open-source Bolt launcher does: Jagex's own sign-in page in the
// console's WebView2 (web:: above), then the game session, then RuneLite's credentials file
// (LocalState\.runelite\credentials.properties). Nothing of the player's goes anywhere but Jagex.
namespace jx {
using namespace winrt::Windows::Security::Cryptography;
using namespace winrt::Windows::Security::Cryptography::Core;
using namespace winrt::Windows::Web::Http;
using namespace winrt::Windows::Data::Json;
using winrt::Windows::Foundation::Uri;

const wchar_t kOrigin[] = L"https://account.jagex.com";
const wchar_t kLauncherClient[] = L"com_jagex_auth_desktop_launcher";
const wchar_t kRedirect[] = L"https://secure.runescape.com/m=weblogin/launcher-redirect";
const wchar_t kConsentClient[] = L"1fddee4e-b100-4f4e-b2b0-097f9088f9d2";
const wchar_t kGameSession[] = L"https://auth.jagex.com/game-session/v1";

std::wstring CredFile() { return g_local + L"\\.runelite\\credentials.properties"; }
bool HaveCredentials() {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    return GetFileAttributesExW(CredFile().c_str(), GetFileExInfoStandard, &a) && (a.nFileSizeLow > 20 || a.nFileSizeHigh);
}

std::wstring B64Url(winrt::Windows::Storage::Streams::IBuffer const& b) {
    std::wstring s = CryptographicBuffer::EncodeToBase64String(b).c_str();
    for (auto& c : s) { if (c == L'+') c = L'-'; else if (c == L'/') c = L'_'; }
    while (!s.empty() && s.back() == L'=') s.pop_back();
    return s;
}
std::wstring Random(uint32_t bytes) { return B64Url(CryptographicBuffer::GenerateRandom(bytes)); }
std::wstring Enc(std::wstring const& v) { return Uri::EscapeComponent(v).c_str(); }

// value of key in "a=1&b=2" (also after # or ?)
std::wstring Param(std::wstring const& url, std::wstring const& key) {
    for (wchar_t sep : {L'?', L'#'}) {
        size_t at = url.find(sep);
        if (at == std::wstring::npos) continue;
        std::wstring q = url.substr(at + 1);
        size_t i = 0;
        while (i <= q.size()) {
            size_t amp = q.find(L'&', i);
            if (amp == std::wstring::npos) amp = q.size();
            std::wstring kv = q.substr(i, amp - i);
            size_t eq = kv.find(L'=');
            if (eq != std::wstring::npos && kv.substr(0, eq) == key)
                return Uri::UnescapeComponent(kv.substr(eq + 1)).c_str();
            i = amp + 1;
        }
    }
    return L"";
}

winrt::Windows::Foundation::IAsyncOperation<winrt::hstring> Send(HttpRequestMessage req) {
    HttpClient http;
    req.Headers().Accept().TryParseAdd(L"application/json");
    auto resp = co_await http.SendRequestAsync(req);
    winrt::hstring body = co_await resp.Content().ReadAsStringAsync();
    if (!resp.IsSuccessStatusCode()) {
        Log("sign-in: %s answered %d", Narrow(req.RequestUri().AbsoluteUri().c_str()).c_str(), (int)resp.StatusCode());
        co_return L"";
    }
    co_return body;
}

std::wstring NameOf(JsonObject const& a) {
    return a.HasKey(L"displayName") && a.GetNamedValue(L"displayName").ValueType() == JsonValueType::String
               ? a.GetNamedString(L"displayName").c_str() : L"";
}
// which character plays: the first one with a display name (a Jagex Account can hold a new, unnamed one too: 12-07
// it opened on "Set display name" for the player's second character). TO DO: a picker when several have names.
uint32_t Pick(JsonArray const& list) {
    for (uint32_t i = 0; i < list.Size(); i++) if (!NameOf(list.GetObjectAt(i)).empty()) return i;
    return 0;
}

// A saved file without a display name (an older sign-in picked an unnamed character): ask Jagex for the
// characters again with the saved game session and switch to a named one.
winrt::Windows::Foundation::IAsyncAction UseNamedCharacter() {
    try {
        std::string text;
        if (FILE* f = _wfopen(CredFile().c_str(), L"rb")) {
            char b[1024];
            size_t n = fread(b, 1, sizeof(b), f);
            text.assign(b, n);
            fclose(f);
        }
        auto value = [&](const char* key) {
            size_t at = text.find(std::string(key) + "=");
            if (at == std::string::npos) return std::string();
            at += strlen(key) + 1;
            size_t end = text.find_first_of("\r\n", at);
            return text.substr(at, end == std::string::npos ? std::string::npos : end - at);
        };
        std::string session = value("JX_SESSION_ID");
        if (session.empty() || !value("JX_DISPLAY_NAME").empty()) co_return;
        HttpRequestMessage acc(HttpMethod::Get(), Uri(winrt::hstring(std::wstring(kGameSession) + L"/accounts")));
        acc.Headers().Authorization(Headers::HttpCredentialsHeaderValue(L"Bearer", winrt::to_hstring(session)));
        winrt::hstring aj = co_await Send(acc);
        if (aj.empty()) co_return;
        auto list = JsonArray::Parse(aj);
        if (list.Size() == 0) co_return;
        auto pick = list.GetObjectAt(Pick(list));
        std::wstring name = NameOf(pick);
        if (name.empty()) { Log("character: none has a name yet"); co_return; }
        std::string out = "JX_CHARACTER_ID=" + Narrow(pick.GetNamedString(L"accountId", L"").c_str()) + "\nJX_SESSION_ID=" + session +
                          "\nJX_DISPLAY_NAME=" + Narrow(name) + "\n";
        if (FILE* f = _wfopen(CredFile().c_str(), L"wb")) {
            fwrite(out.data(), 1, out.size(), f);
            fclose(f);
            Log("character: switched to the named one (%u on the account)", list.Size());
        }
    } catch (...) {
        Log("character: check failed");
    }
}

// The whole sign-in. true = credentials.properties written.
winrt::Windows::Foundation::IAsyncOperation<bool> SignIn() {
    try {
        Log("sign-in: Jagex Account (no saved game session)");
        // 1. Jagex's sign-in page, PKCE
        std::wstring verifier = Random(48), state = Random(16);
        auto hash = HashAlgorithmProvider::OpenAlgorithm(HashAlgorithmNames::Sha256())
                        .HashData(CryptographicBuffer::ConvertStringToBinary(winrt::hstring(verifier), BinaryStringEncoding::Utf8));
        std::wstring start = std::wstring(kOrigin) + L"/oauth2/auth?auth_method=&login_type=&flow=launcher&response_type=code" +
                             L"&client_id=" + kLauncherClient + L"&redirect_uri=" + Enc(kRedirect) +
                             L"&code_challenge=" + B64Url(hash) + L"&code_challenge_method=S256&prompt=login" +
                             L"&scope=" + Enc(L"openid offline gamesso.token.create user.profile.read") + L"&state=" + state;
        std::wstring back = (co_await web::Open(start)).c_str();
        std::wstring code = Param(back, L"code");
        if (code.empty() || Param(back, L"state") != state) { Log("sign-in: no code from the sign-in page"); co_return false; }

        // 2. code -> tokens (we only need the id_token)
        HttpRequestMessage tok(HttpMethod::Post(), Uri(winrt::hstring(std::wstring(kOrigin) + L"/oauth2/token")));
        std::wstring form = L"grant_type=authorization_code&client_id=" + std::wstring(kLauncherClient) + L"&code=" + Enc(code) +
                            L"&code_verifier=" + verifier + L"&redirect_uri=" + Enc(kRedirect);
        tok.Content(HttpStringContent(winrt::hstring(form), winrt::Windows::Storage::Streams::UnicodeEncoding::Utf8,
                                      L"application/x-www-form-urlencoded"));
        winrt::hstring tj = co_await Send(tok);
        if (tj.empty()) co_return false;
        std::wstring idToken = JsonObject::Parse(tj).GetNamedString(L"id_token", L"").c_str();
        if (idToken.empty()) { Log("sign-in: no id_token"); co_return false; }

        // 3. the game's consent step: an id_token for the game client (comes back on http://localhost#...)
        std::wstring nonce = Random(32), state2 = Random(16);
        std::wstring consent = std::wstring(kOrigin) + L"/oauth2/auth?id_token_hint=" + Enc(idToken) + L"&nonce=" + nonce +
                               L"&prompt=consent&redirect_uri=" + Enc(L"http://localhost") + L"&response_type=" + Enc(L"id_token code") +
                               L"&state=" + state2 + L"&client_id=" + kConsentClient + L"&scope=" + Enc(L"openid offline");
        std::wstring back2 = (co_await web::Open(consent)).c_str();
        std::wstring gameToken = Param(back2, L"id_token");
        if (gameToken.empty()) { Log("sign-in: no game id_token from the consent step"); co_return false; }

        // 4. game session
        HttpRequestMessage ses(HttpMethod::Post(), Uri(winrt::hstring(std::wstring(kGameSession) + L"/sessions")));
        JsonObject body;
        body.SetNamedValue(L"idToken", JsonValue::CreateStringValue(winrt::hstring(gameToken)));
        ses.Content(HttpStringContent(body.Stringify(), winrt::Windows::Storage::Streams::UnicodeEncoding::Utf8, L"application/json"));
        winrt::hstring sj = co_await Send(ses);
        if (sj.empty()) co_return false;
        std::wstring session = JsonObject::Parse(sj).GetNamedString(L"sessionId", L"").c_str();
        if (session.empty()) { Log("sign-in: no sessionId"); co_return false; }

        // 5. characters on the account: the first one plays (most have one)
        HttpRequestMessage acc(HttpMethod::Get(), Uri(winrt::hstring(std::wstring(kGameSession) + L"/accounts")));
        acc.Headers().Authorization(Headers::HttpCredentialsHeaderValue(L"Bearer", winrt::hstring(session)));
        winrt::hstring aj = co_await Send(acc);
        if (aj.empty()) co_return false;
        auto list = JsonArray::Parse(aj);
        if (list.Size() == 0) { Log("sign-in: the account has no characters yet"); co_return false; }
        auto first = list.GetObjectAt(Pick(list));
        std::wstring charId = first.GetNamedString(L"accountId", L"").c_str();
        std::wstring name = NameOf(first);
        Log("sign-in: OK, %u character(s), playing %s", list.Size(), name.empty() ? "one with no name yet" : "the first named one");

        // 6. RuneLite's credentials file (as --insecure-write-credentials writes it)
        CreateDirectoryW((g_local + L"\\.runelite").c_str(), nullptr);
        std::string out = "JX_CHARACTER_ID=" + Narrow(charId) + "\nJX_SESSION_ID=" + Narrow(session) +
                          "\nJX_DISPLAY_NAME=" + Narrow(name) + "\n";
        FILE* f = _wfopen(CredFile().c_str(), L"wb");
        if (!f) { Log("sign-in: could not write the credentials file"); co_return false; }
        fwrite(out.data(), 1, out.size(), f);
        fclose(f);
        co_return true;
    } catch (winrt::hresult_error const& e) {
        Log("sign-in: error 0x%08lx %s", (unsigned long)e.code(), Narrow(e.message().c_str()).c_str());
    } catch (...) {
        Log("sign-in: error");
    }
    co_return false;
}
}

std::atomic<bool> g_ready{false}, g_activated{false};
winrt::fire_and_forget SignInThenJava();
// RuneLite's Skybox plugin (built in, Jagex-allowed) paints the sky instead of black. On for every player unless
// they have chosen themselves: a profile that already names it is left alone. A brand-new player's profile is
// written by RuneLite on its first start, so the sky comes from the second start.
void SkyboxOn() {
    std::wstring dir = g_local + L"\\.runelite\\profiles2\\";
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"*.properties").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring path = dir + fd.cFileName;
        std::string text;
        if (FILE* f = _wfopen(path.c_str(), L"rb")) {
            char b[8192];
            size_t n;
            while ((n = fread(b, 1, sizeof(b), f)) > 0) text.append(b, n);
            fclose(f);
        }
        if (text.find("runelite.skyboxplugin=") != std::string::npos) continue;
        if (FILE* f = _wfopen(path.c_str(), L"ab")) {
            const char* line = (!text.empty() && text.back() != '\n') ? "\nrunelite.skyboxplugin=true\n" : "runelite.skyboxplugin=true\n";
            fwrite(line, 1, strlen(line), f);
            fclose(f);
            Log("settings: Skybox switched on");
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

std::atomic<bool> g_gameUp{false};   // the game picture is set up: Run's window loop hands over to the dispatcher
void LaunchJavaThread() {   // UI thread
    if (g_jar.empty()) SkyboxOn();
    MakeSwapChain(CoreWindow::GetForCurrentThread());
    { std::lock_guard<std::mutex> l(g_inMu); g_events.clear(); }   // nothing typed for the sign-in page reaches the game
    g_gameUp = true;
    std::thread([] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        RunJava();
        Log("DONE");
    }).detach();
}
void StartJava() {   // UI thread, from Run and from activation: the second one to come starts Java
    if (!g_ready || !g_activated || g_javaStarted.exchange(true)) return;
    if (g_jar.empty()) { SignInThenJava(); return; }   // Old School RuneScape needs a Jagex Account
    Log("program: %s", g_jar.empty() ? "Old School RuneScape (RuneLite)" : Narrow(g_jar).c_str());
    LaunchJavaThread();
}

winrt::fire_and_forget SignInThenJava() {
    if (jx::HaveCredentials()) {
        co_await jx::UseNamedCharacter();
        co_await winrt::resume_foreground(g_disp);
        Log("program: Old School RuneScape (RuneLite)");
        LaunchJavaThread();
        co_return;
    }
    bool ok = false;
    try { ok = co_await jx::SignIn(); } catch (...) { Log("sign-in: stopped by an error"); }
    co_await winrt::resume_foreground(g_disp);
    try { web::Close(); } catch (winrt::hresult_error const& e) { Log("sign-in page: close failed 0x%08lx", (unsigned long)e.code()); } catch (...) {}
    Log(ok ? "sign-in: saved, starting the game" : "sign-in: not done, the game starts at its own sign-in screen");
    Log("program: Old School RuneScape (RuneLite)");
    LaunchJavaThread();
}

struct App : implements<App, IFrameworkViewSource, IFrameworkView> {
    IFrameworkView CreateView() { return *this; }
    void Initialize(CoreApplicationView const& view) {
        CoreApplication::Suspending([](auto&&, auto&&) { RunState("suspended"); });
        CoreApplication::Resuming([](auto&&, auto&&) { RunState("running"); });
        view.Activated([](auto&&, winrt::Windows::ApplicationModel::Activation::IActivatedEventArgs const& a) {
            CoreWindow::GetForCurrentThread().Activate();
            using namespace winrt::Windows::ApplicationModel::Activation;
            std::wstring jar;
            if (a.Kind() == ActivationKind::Protocol) {
                auto uri = a.as<ProtocolActivatedEventArgs>().Uri();
                Log("link: %s", Narrow(uri.AbsoluteUri().c_str()).c_str());
                for (auto const& e : uri.QueryParsed()) {
                    std::wstring k = e.Name().c_str();
                    if (k == L"jar") jar = e.Value().c_str();
                    else if (k == L"launchOnExit") g_exitUri = e.Value().c_str();
                    else if (k == L"j2me") g_j2me = e.Value() == L"1";
                }
            }
            if (g_activated) {
                if (jar != g_jar) Log("already running %s, can't switch to another program", Narrow(g_jar).c_str());
                return;
            }
            g_jar = jar;
            g_activated = true;
            StartJava();   // starts now if Run has set things up, else Run starts it
        });
    }
    void Load(hstring const&) {}
    void Uninitialize() {}
    void SetWindow(CoreWindow const&) {}
    void Run() {
        g_local = winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path().c_str();
        g_log = _wfsopen((g_local + L"\\host.log").c_str(), L"w", _SH_DENYNO);
        Log("Java Probe host start");
        if (g_base && g_base->version >= 2 && g_base->top_version) Log("Game Vault · Java %s (%s)", Narrow(g_base->top_version).c_str(), Narrow(g_base->top_from).c_str());
        HookInput(CoreWindow::GetForCurrentThread());
        g_ready = true;
        StartJava();   // Java needs both: this setup and the activation (it says which program)
        // until the game is up (the sign-in page may come first) the pad is read here; then the dispatcher waits
        auto disp = CoreWindow::GetForCurrentThread().Dispatcher();
        while (!g_gameUp && !g_quit) {
            disp.ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
            try { web::Pad(); } catch (...) {}
            Sleep(16);
        }
        disp.ProcessEvents(CoreProcessEventsOption::ProcessUntilQuit);
    }
};

}  // namespace

// WebView2 loads some Windows functions on first use that the Xbox does not have: a missing one raises 0xC06D007F with
// a DelayLoadInfo, and we answer with a stand-in that reports success (as Game Vault · Web does). Nothing else is touched.
BOOL WINAPI DoneStandIn() { return TRUE; }
extern "C" __declspec(dllimport) PVOID WINAPI AddVectoredExceptionHandler(ULONG, PVECTORED_EXCEPTION_HANDLER);
LONG WINAPI DelayLoadStandIn(EXCEPTION_POINTERS* e) {
    DWORD code = e->ExceptionRecord->ExceptionCode;
    if ((code != VcppException(ERROR_SEVERITY_ERROR, ERROR_PROC_NOT_FOUND) &&
         code != VcppException(ERROR_SEVERITY_ERROR, ERROR_MOD_NOT_FOUND)) ||
        e->ExceptionRecord->NumberParameters < 1)
        return EXCEPTION_CONTINUE_SEARCH;
    auto* dli = reinterpret_cast<DelayLoadInfo*>(e->ExceptionRecord->ExceptionInformation[0]);
    Log("not on the Xbox, stand-in used: %s!%s", dli->szDll ? dli->szDll : "?", dli->dlp.fImportByName ? dli->dlp.szProcName : "(ordinal)");
    dli->pfnCur = reinterpret_cast<FARPROC>(DoneStandIn);
    return EXCEPTION_CONTINUE_EXECUTION;
}

LONG WINAPI CrashFilter(EXCEPTION_POINTERS*) {
    RunState("crashed");
    return EXCEPTION_CONTINUE_SEARCH;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    AddVectoredExceptionHandler(1, DelayLoadStandIn);
    init_apartment();
    SetUnhandledExceptionFilter(CrashFilter);
    if (g_base && g_base->version >= 2 && g_base->set_crash_filter)   // Windows skips a filter in this module then
        g_base->set_crash_filter([](void* p) -> long { return CrashFilter(static_cast<EXCEPTION_POINTERS*>(p)); });
    RunState("running");
    if (g_base && g_base->version >= 2 && g_base->mark_good)
        std::thread([] { Sleep(45000); g_base->mark_good(); }).detach();
    CoreApplication::Run(make<App>());
    return 0;
}

extern "C" __declspec(dllexport) int JavaTopMain(const JavaBaseApi* api) {
    g_base = api;
    return wWinMain(nullptr, nullptr, nullptr, 0);
}
