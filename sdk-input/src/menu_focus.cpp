#include <windows.h>
#include <cstdlib>
#include <string>

// A separate foreground window lets Darner suspend its own keyboard polling.
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int) {
    const DWORD parent = wcstoul(args, nullptr, 10);
    HANDLE lifetime = OpenProcess(SYNCHRONIZE, FALSE, parent);
    if (!lifetime) return 1;
    const auto caption = L"Darner menu input " + std::to_wstring(parent);
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_LAYERED, L"STATIC", caption.c_str(),
        WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    if (!window) return 2;
    SetLayeredWindowAttributes(window, 0, 1, LWA_ALPHA);
    MSG msg;
    while (MsgWaitForMultipleObjects(1, &lifetime, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_APP + 1 && GetForegroundWindow() == window) {
                HWND title = reinterpret_cast<HWND>(msg.wParam);
                DWORD owner = 0;
                GetWindowThreadProcessId(title, &owner);
                if (owner == parent) SetForegroundWindow(title);
                ShowWindow(window, SW_HIDE);
            } else if (msg.message==WM_MOUSEWHEEL) {
                HWND overlay=FindWindowW(L"Gta6ModSdkExternalWindow",L"gta6-mod-sdk");
                DWORD owner=0;
                GetWindowThreadProcessId(overlay,&owner);
                if(owner==parent) PostMessageW(overlay,WM_MOUSEWHEEL,msg.wParam,msg.lParam);
            } else {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
    return 0;
}
