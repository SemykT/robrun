#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <algorithm>
#include <cwchar>

namespace {
constexpr wchar_t kClassName[] = L"RobRunLocalEspOverlay";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kRefreshMs = 33;
constexpr COLORREF kPlayerColor = RGB(70, 220, 120);
constexpr COLORREF kNpcColor = RGB(255, 190, 60);
constexpr COLORREF kItemColor = RGB(90, 170, 255);

struct Point { int x{}, y{}; };
struct Entity {
    char type{};
    std::string name;
    int x{}, y{}, w{}, h{}, hp{};
    float distance{};
    std::vector<Point> bones;
};

HWND g_window{};
bool g_visible = true;
std::vector<Entity> g_entities;
std::filesystem::path g_dataPath;

std::vector<std::string> split(const std::string& s, char delim) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, delim)) out.push_back(item);
    return out;
}

bool toInt(const std::string& s, int& out) {
    try { size_t n{}; int v = std::stoi(s, &n); if (n != s.size()) return false; out = v; return true; }
    catch (...) { return false; }
}
bool toFloat(const std::string& s, float& out) {
    try { size_t n{}; float v = std::stof(s, &n); if (n != s.size()) return false; out = v; return true; }
    catch (...) { return false; }
}

void loadEntities() {
    std::ifstream in(g_dataPath);
    if (!in) { g_entities.clear(); return; }
    std::vector<Entity> next;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto f = split(line, '|');
        if (f.size() < 8 || f[0].size() != 1) continue;
        Entity e{};
        e.type = f[0][0];
        e.name = f[1];
        if (!toInt(f[2], e.x) || !toInt(f[3], e.y) ||
            !toInt(f[4], e.w) || !toInt(f[5], e.h) ||
            !toInt(f[6], e.hp) || !toFloat(f[7], e.distance)) continue;
        if (e.w <= 0 || e.h <= 0 || e.w > 5000 || e.h > 5000) continue;
        e.hp = std::clamp(e.hp, 0, 100);
        if (e.type == 'P' && f.size() >= 9) {
            for (const auto& pair : split(f[8], ';')) {
                auto xy = split(pair, ',');
                if (xy.size() != 2) continue;
                Point p{};
                if (toInt(xy[0], p.x) && toInt(xy[1], p.y)) e.bones.push_back(p);
            }
        }
        if (e.type == 'P' || e.type == 'N' || e.type == 'I') next.push_back(std::move(e));
    }
    g_entities.swap(next);
}

void line(HDC dc, int x1, int y1, int x2, int y2, COLORREF color, int width = 2) {
    HPEN pen = CreatePen(PS_SOLID, width, color);
    HGDIOBJ old = SelectObject(dc, pen);
    MoveToEx(dc, x1, y1, nullptr);
    LineTo(dc, x2, y2);
    SelectObject(dc, old);
    DeleteObject(pen);
}
void text(HDC dc, int x, int y, const std::string& value, COLORREF color) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    std::wstring w(value.begin(), value.end());
    TextOutW(dc, x, y, w.c_str(), static_cast<int>(w.size()));
}
void drawEntity(HDC dc, const Entity& e, int screenW, int screenH) {
    const COLORREF color = e.type == 'P' ? kPlayerColor : (e.type == 'N' ? kNpcColor : kItemColor);
    const int x2 = e.x + e.w, y2 = e.y + e.h;
    HPEN pen = CreatePen(PS_SOLID, 2, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
    Rectangle(dc, e.x, e.y, x2, y2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);

    if (e.type != 'I') {
        const int barX = e.x - 7;
        RECT bg{ barX, e.y, barX + 4, y2 };
        HBRUSH dark = CreateSolidBrush(RGB(35, 35, 35));
        FillRect(dc, &bg, dark);
        DeleteObject(dark);
        const int filled = (e.h * e.hp) / 100;
        RECT hp{ barX, y2 - filled, barX + 4, y2 };
        HBRUSH green = CreateSolidBrush(RGB(70, 220, 120));
        FillRect(dc, &hp, green);
        DeleteObject(green);
        text(dc, e.x, e.y - 34, e.name, color);
        text(dc, e.x, e.y - 18, "HP " + std::to_string(e.hp) + "  " +
             std::to_string(static_cast<int>(e.distance)) + "m", color);
    } else {
        text(dc, e.x, e.y - 18, e.name + "  " +
             std::to_string(static_cast<int>(e.distance)) + "m", color);
    }

    if (e.type == 'P') {
        const int cx = e.x + e.w / 2;
        line(dc, screenW / 2, screenH - 2, cx, y2, RGB(90, 210, 150), 1);
        // Skeleton edges for the documented 14-point layout.
        static constexpr int edges[][2] = {
            {0,1},{1,2},{2,3},{1,4},{4,5},{5,6},{1,7},{7,8},{8,9},
            {3,10},{10,11},{3,12},{12,13}
        };
        for (const auto& edge : edges) {
            if (edge[0] < static_cast<int>(e.bones.size()) &&
                edge[1] < static_cast<int>(e.bones.size())) {
                const Point a = e.bones[edge[0]], b = e.bones[edge[1]];
                line(dc, a.x, a.y, b.x, b.y, color, 1);
            }
        }
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER:
        loadEntities();
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    case WM_HOTKEY:
        if (wp == 1) {
            g_visible = !g_visible;
            ShowWindow(hwnd, g_visible ? SW_SHOW : SW_HIDE);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc{}; GetClientRect(hwnd, &rc);
        HBRUSH clear = CreateSolidBrush(RGB(0, 0, 0));
        FillRect(dc, &rc, clear);
        DeleteObject(clear);
        SetBkMode(dc, TRANSPARENT);
        const int sw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        const int sh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        for (const auto& e : g_entities) drawEntity(dc, e, sw, sh);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, kTimerId);
        UnregisterHotKey(hwnd, 1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    g_dataPath = std::filesystem::path(exe).parent_path() / L"esp_data.txt";

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc)) return 1;

    const int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    g_window = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW,
        kClassName, L"ROB RUN Local ESP DevKit",
        WS_POPUP, x, y, w, h, nullptr, nullptr, instance, nullptr);
    if (!g_window) return 2;

    SetLayeredWindowAttributes(g_window, RGB(0, 0, 0), 0, LWA_COLORKEY);
    RegisterHotKey(g_window, 1, 0, VK_F1);
    SetTimer(g_window, kTimerId, kRefreshMs, nullptr);
    ShowWindow(g_window, SW_SHOW);
    UpdateWindow(g_window);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
