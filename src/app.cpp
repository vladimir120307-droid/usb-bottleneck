// The window, the icon next to the clock and the notifications.
#include "picture.h"
#include "report.h"
#include "resource.h"
#include "text.h"
#include <windowsx.h>
#include <dbt.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <initguid.h>
#include <usbiodef.h>
#include <algorithm>
#include <memory>
#include <thread>

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t NAME[] = L"usb-bottleneck";
constexpr wchar_t RUN_KEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", QUIET_KEY[] = L"Software\\usb-bottleneck\\Quiet";
constexpr UINT FROM_ICON = WM_APP + 1, HAVE_READ = WM_APP + 2, COME_FORWARD = WM_APP + 3;
enum Command { SHOW = 1, AGAIN, COPY, WATCH, QUIT, QUIET = 100 };

/** What runs when Windows starts. The value being there is also what "watching" means. */
std::wstring startCommand() {
    wchar_t path[MAX_PATH * 4];
    GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    return L"\"" + std::wstring(path) + L"\" --background";
}

bool isQuiet(const std::wstring& id) { return RegGetValueW(HKEY_CURRENT_USER, QUIET_KEY, id.c_str(), RRF_RT_REG_DWORD, nullptr, nullptr, nullptr) == ERROR_SUCCESS; }

bool systemIsDark() {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return !light;
}

class App {
public:
    bool start(HINSTANCE instance, bool demo, bool background) {
        demo_ = demo;
        instance_ = instance;
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, draw_.GetAddressOf()))) return false;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write_.GetAddressOf())))) return false;
        picture_ = std::make_unique<Picture>(*write_.Get());
        view_.dark = systemIsDark();
        view_.reading = true;
        view_.watching = !demo && RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, NAME, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
        if (view_.watching) setWatching(true);  // the program may have been moved since

        WNDCLASSEXW c{sizeof c};
        c.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
            if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
            auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(h, GWLP_USERDATA));
            if (!app) return DefWindowProcW(h, m, w, l);
            app->window_ = h;
            return app->handle(m, w, l);
        };
        c.hInstance = instance;
        c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        c.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(FINE));
        c.lpszClassName = NAME;
        RegisterClassExW(&c);
        const float scale = static_cast<float>(GetDpiForSystem()) / 96;
        if (!CreateWindowExW(0, NAME, demo ? L"USB bottleneck, demo" : L"USB bottleneck", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                             static_cast<int>(620 * scale), static_cast<int>(700 * scale), nullptr, nullptr, instance, this)) return false;
        if (!background) ShowWindow(window_, SW_SHOWDEFAULT);
        return true;
    }

private:
    HINSTANCE instance_{};
    HWND window_{};
    HICON small_{};
    ComPtr<ID2D1Factory> draw_;
    ComPtr<IDWriteFactory> write_;
    ComPtr<ID2D1HwndRenderTarget> target_;
    std::unique_ptr<Picture> picture_;
    View view_;
    Computer computer_;
    Watcher watcher_;
    float height_ = 0;
    int demoStep_ = 0, wheel_ = 0;
    bool demo_ = false, busy_ = false, again_ = false, iconShown_ = false;
    const UINT explorerStarted_ = RegisterWindowMessageW(L"TaskbarCreated");

    float scale() const { return static_cast<float>(GetDpiForWindow(window_)) / 96; }

    LRESULT handle(UINT m, WPARAM w, LPARAM l) {
        switch (m) {
        case WM_CREATE: {
            for (const GUID& kind : {GUID_DEVINTERFACE_USB_DEVICE, GUID_DEVINTERFACE_USB_HUB}) {
                DEV_BROADCAST_DEVICEINTERFACE_W filter{sizeof filter, DBT_DEVTYP_DEVICEINTERFACE};
                filter.dbcc_classguid = kind;
                RegisterDeviceNotificationW(window_, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);
            }
            applyTheme();
            showIcon(view_.watching);
            read();
            return 0;
        }
        case WM_DEVICECHANGE:
            // Drive letters come a moment later. Every new event starts the wait again.
            if (w == DBT_DEVICEARRIVAL || w == DBT_DEVICEREMOVECOMPLETE) SetTimer(window_, 1, 1500, nullptr);
            return TRUE;
        case WM_TIMER:
            KillTimer(window_, 1);
            read();
            return 0;
        case HAVE_READ:
            busy_ = false;
            take(std::unique_ptr<Computer>(reinterpret_cast<Computer*>(l)));
            if (again_) read();
            return 0;
        case WM_PAINT: paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_SIZE:
            if (target_) target_->Resize({LOWORD(l), HIWORD(l)});
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_GETMINMAXINFO: {
            auto& limits = *reinterpret_cast<MINMAXINFO*>(l);
            limits.ptMinTrackSize = {static_cast<LONG>(460 * scale()), static_cast<LONG>(320 * scale())};
            return 0;
        }
        case WM_DPICHANGED: {
            const RECT& r = *reinterpret_cast<const RECT*>(l);
            target_.Reset();
            SetWindowPos(window_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_SETTINGCHANGE:
            view_.dark = systemIsDark();
            applyTheme();
            return 0;
        case WM_MOUSEWHEEL:
            wheel_ += GET_WHEEL_DELTA_WPARAM(w);
            scrollTo(view_.scroll - static_cast<float>(wheel_) * 0.6f);
            wheel_ = 0;
            return 0;
        case WM_LBUTTONDOWN:
            if (static_cast<float>(GET_X_LPARAM(l)) / scale() < view_.size.width - 14 || !overlap() || onSwitch(l)) return 0;
            SetCapture(window_);
            [[fallthrough]];
        case WM_MOUSEMOVE:
            if (GetCapture() == window_) {
                const float room = view_.size.height - Picture::FOOTER, y = static_cast<float>(GET_Y_LPARAM(l)) / scale();
                scrollTo((y / room - 0.5f) * (room + overlap()) + overlap() / 2);
            }
            return 0;
        case WM_LBUTTONUP:
            if (GetCapture() == window_) ReleaseCapture();
            else if (onSwitch(l)) run(WATCH);
            return 0;
        case WM_SETCURSOR: {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(window_, &p);
            if (LOWORD(l) == HTCLIENT && onSwitch(MAKELPARAM(p.x, p.y))) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; }
            break;
        }
        case WM_CONTEXTMENU: menu(l == -1 ? POINT{} : POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)}, l == -1); return 0;
        case WM_KEYDOWN:
            if (w == VK_F5) run(AGAIN);
            else if (w == VK_SPACE) run(WATCH);
            else if (w == 'C' && GetKeyState(VK_CONTROL) < 0) run(COPY);
            else if (w == VK_ESCAPE) SendMessageW(window_, WM_CLOSE, 0, 0);
            else if (w == VK_UP || w == VK_DOWN) scrollTo(view_.scroll + (w == VK_UP ? -40.f : 40.f));
            else if (w == VK_PRIOR || w == VK_NEXT) scrollTo(view_.scroll + (w == VK_PRIOR ? -1.f : 1.f) * (view_.size.height - Picture::FOOTER - 40));
            else if (w == VK_HOME || w == VK_END) scrollTo(w == VK_HOME ? 0 : height_);
            return 0;
        case FROM_ICON:
            switch (LOWORD(l)) {
            case NIN_SELECT: case NIN_KEYSELECT: case NIN_BALLOONUSERCLICK: run(SHOW); break;
            case WM_CONTEXTMENU: menu({GET_X_LPARAM(w), GET_Y_LPARAM(w)}, false); break;
            default: break;
            }
            return 0;
        case COME_FORWARD: run(SHOW); return 0;
        case WM_CLOSE:
            if (view_.watching) ShowWindow(window_, SW_HIDE);
            else DestroyWindow(window_);
            return 0;
        case WM_DESTROY:
            showIcon(false);
            PostQuitMessage(0);
            return 0;
        default:
            if (m == explorerStarted_ && iconShown_) { iconShown_ = false; showIcon(true); }
            break;
        }
        return DefWindowProcW(window_, m, w, l);
    }

    /** Asks Windows on another thread: a device that hangs can keep the answer waiting for seconds. */
    void read() {
        again_ = busy_;
        if (busy_) return;
        if (demo_) { take(std::make_unique<Computer>(demoComputer(demoStep_))); return; }
        busy_ = true;
        std::thread([window = window_] {
            auto found = std::make_unique<Computer>(understand(readFacts()));
            if (PostMessageW(window, HAVE_READ, 0, reinterpret_cast<LPARAM>(found.get()))) found.release();
        }).detach();
    }

    void take(std::unique_ptr<Computer> found) {
        computer_ = std::move(*found);
        view_.reading = false;
        if (iconShown_) showIcon(true);
        for (const News& news : watcher_.look(computer_)) {
            if ((view_.watching || demo_) && !isQuiet(news.id) && GetForegroundWindow() != window_) say(news);
        }
        InvalidateRect(window_, nullptr, FALSE);
    }

    void paint() {
        PAINTSTRUCT p;
        BeginPaint(window_, &p);
        RECT r;
        GetClientRect(window_, &r);
        if (!target_) {
            const float dpi = 96 * scale();
            draw_->CreateHwndRenderTarget(D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), dpi, dpi),
                                          D2D1::HwndRenderTargetProperties(window_, {static_cast<UINT32>(r.right), static_cast<UINT32>(r.bottom)}), &target_);
        }
        if (target_ && r.right && r.bottom) {
            view_.size = target_->GetSize();
            target_->BeginDraw();
            height_ = picture_->draw(*target_.Get(), computer_, view_);
            if (target_->EndDraw() == D2DERR_RECREATE_TARGET) { target_.Reset(); InvalidateRect(window_, nullptr, FALSE); }
            if (view_.scroll > overlap()) scrollTo(view_.scroll);
        }
        EndPaint(window_, &p);
    }

    /** How much of the picture doesn't fit into the window. */
    float overlap() const { return std::max(0.f, height_ - view_.size.height); }
    bool onSwitch(LPARAM at) const { return static_cast<float>(GET_Y_LPARAM(at)) / scale() > view_.size.height - Picture::FOOTER; }

    void scrollTo(float y) {
        view_.scroll = std::clamp(y, 0.f, overlap());
        InvalidateRect(window_, nullptr, FALSE);
    }

    void applyTheme() {
        const BOOL dark = view_.dark;
        DwmSetWindowAttribute(window_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
        InvalidateRect(window_, nullptr, FALSE);
    }

    NOTIFYICONDATAW icon() const {
        NOTIFYICONDATAW n{sizeof n};
        n.hWnd = window_;
        n.uID = 1;
        return n;
    }

    void showIcon(bool on) {
        NOTIFYICONDATAW n = icon();
        if (!on) {
            if (iconShown_) Shell_NotifyIconW(NIM_DELETE, &n);
            iconShown_ = false;
            return;
        }
        const auto findings = judge(computer_);
        n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
        n.uCallbackMessage = FROM_ICON;
        const UINT dpi = GetDpiForWindow(window_);
        if (small_) DestroyIcon(small_);
        small_ = static_cast<HICON>(LoadImageW(instance_, MAKEINTRESOURCEW(findings.empty() ? FINE : SLOW), IMAGE_ICON, GetSystemMetricsForDpi(SM_CXSMICON, dpi), GetSystemMetricsForDpi(SM_CYSMICON, dpi), 0));
        n.hIcon = small_;
        const std::wstring tip = findings.empty() ? L"USB: everything runs as fast as it can" : findings.size() == 1 ? L"USB: " + findings[0].device->name.substr(0, 90) + L" is held back"
                                                                                                                   : L"USB: " + std::to_wstring(findings.size()) + L" devices are held back";
        wcsncpy_s(n.szTip, tip.c_str(), _TRUNCATE);
        if (Shell_NotifyIconW(iconShown_ ? NIM_MODIFY : NIM_ADD, &n) && !iconShown_) {
            iconShown_ = true;
            n.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &n);
        }
    }

    void say(const News& news) {
        if (!iconShown_) showIcon(true);
        NOTIFYICONDATAW n = icon();
        n.uFlags = NIF_INFO;
        n.dwInfoFlags = static_cast<DWORD>(news.good ? NIIF_INFO : NIIF_WARNING);
        wcsncpy_s(n.szInfoTitle, news.title.c_str(), _TRUNCATE);
        wcsncpy_s(n.szInfo, news.text.c_str(), _TRUNCATE);
        Shell_NotifyIconW(NIM_MODIFY, &n);
    }

    void setWatching(bool on) {
        view_.watching = on;
        if (demo_) return;
        if (on) {
            const std::wstring command = startCommand();
            RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, NAME, REG_SZ, command.c_str(), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
        } else RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, NAME);
    }

    void menu(POINT at, bool atWindow) {
        if (atWindow) ClientToScreen(window_, &at);
        const auto findings = judge(computer_);
        const HMENU m = CreatePopupMenu();
        if (!IsWindowVisible(window_)) {
            AppendMenuW(m, MF_STRING, SHOW, L"Open");
            SetMenuDefaultItem(m, SHOW, FALSE);
        }
        AppendMenuW(m, MF_STRING, AGAIN, L"Look again\tF5");
        AppendMenuW(m, MF_STRING, COPY, L"Copy as text\tCtrl+C");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (view_.watching ? MF_CHECKED : 0u), WATCH, L"Stay in the background and tell me\tSpace");
        for (std::size_t i = 0; i < findings.size() && view_.watching; ++i) {
            AppendMenuW(m, MF_STRING | (isQuiet(findings[i].device->id) ? MF_CHECKED : 0u), QUIET + i, (L"Not about " + findings[i].device->name).c_str());
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, QUIT, L"Quit");
        SetForegroundWindow(window_);  // otherwise the menu stays open when you click elsewhere
        const int chosen = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, window_, nullptr);
        DestroyMenu(m);
        if (chosen >= QUIET && static_cast<std::size_t>(chosen - QUIET) < findings.size()) {
            const std::wstring& id = findings[static_cast<std::size_t>(chosen - QUIET)].device->id;
            const DWORD one = 1;
            if (isQuiet(id)) RegDeleteKeyValueW(HKEY_CURRENT_USER, QUIET_KEY, id.c_str());
            else RegSetKeyValueW(HKEY_CURRENT_USER, QUIET_KEY, id.c_str(), REG_DWORD, &one, sizeof one);
        } else if (chosen) run(chosen);
    }

    void run(int command) {
        switch (command) {
        case SHOW:
            ShowWindow(window_, IsIconic(window_) ? SW_RESTORE : SW_SHOW);
            SetForegroundWindow(window_);
            break;
        case AGAIN:
            demoStep_ = (demoStep_ + 1) % 3;
            read();
            break;
        case COPY: copy(wide(reportText(computer_))); break;
        case WATCH:
            setWatching(!view_.watching);
            showIcon(view_.watching);
            InvalidateRect(window_, nullptr, FALSE);
            break;
        case QUIT: DestroyWindow(window_); break;
        default: break;
        }
    }

    void copy(std::wstring text) {
        for (std::size_t i = 0; (i = text.find(L'\n', i)) != text.npos; i += 2) text.insert(i, 1, L'\r');
        if (!OpenClipboard(window_)) return;
        EmptyClipboard();
        const std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        if (const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
            if (void* p = GlobalLock(memory)) {
                std::copy_n(text.c_str(), text.size() + 1, static_cast<wchar_t*>(p));
                GlobalUnlock(memory);
                if (!SetClipboardData(CF_UNICODETEXT, memory)) GlobalFree(memory);
            }
        }
        CloseClipboard();
    }
};

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR line, int) {
    const bool demo = wcsstr(line, L"--demo") != nullptr, background = wcsstr(line, L"--background") != nullptr;
    // A second start brings the first one to the front.
    const HANDLE only = CreateMutexW(nullptr, TRUE, demo ? L"usb-bottleneck-demo" : L"usb-bottleneck-running");
    if (only && GetLastError() == ERROR_ALREADY_EXISTS) {
        const HWND first = FindWindowW(NAME, demo ? L"USB bottleneck, demo" : L"USB bottleneck");
        DWORD process = 0;
        if (first && !background) {
            GetWindowThreadProcessId(first, &process);
            AllowSetForegroundWindow(process);
            PostMessageW(first, COME_FORWARD, 0, 0);
        }
        return 0;
    }
    App app;
    if (!app.start(instance, demo, background)) return 1;
    for (MSG m; GetMessageW(&m, nullptr, 0, 0) > 0;) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
