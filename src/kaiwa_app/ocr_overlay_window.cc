#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include "kaiwa_app.hpp"
#include "kaiwa_ocr.hpp"
#include "kaiwa_snippet.hpp"
#include "logger/log.hpp"

#include <algorithm>
#include <thread>
#include <commctrl.h>

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hpp"
#endif

#include "settings/manager.hpp"

// ── UTF-8 helpers for vertical text ─────────────────────────────────

// Count UTF-8 codepoints in a null-terminated string
static int utf8CharCount(const char *s)
{
    int count = 0;
    while (*s)
    {
        unsigned char c = static_cast<unsigned char>(*s);
        if (c < 0x80)
            s += 1;
        else if (c < 0xE0)
            s += 2;
        else if (c < 0xF0)
            s += 3;
        else
            s += 4;
        ++count;
    }
    return count;
}

// Insert '\n' between each UTF-8 codepoint so ImGui renders one char per line
static std::string verticalizeText(const std::string &text)
{
    std::string result;
    result.reserve(text.size() * 2);
    bool first = true;
    const unsigned char *s = reinterpret_cast<const unsigned char *>(text.c_str());
    while (*s)
    {
        if (!first)
            result += '\n';
        first = false;
        int len = 1;
        if (*s >= 0xF0)
            len = 4;
        else if (*s >= 0xE0)
            len = 3;
        else if (*s >= 0xC0)
            len = 2;
        result.append(reinterpret_cast<const char *>(s), len);
        s += len;
    }
    return result;
}

// Overlay opacity defaults – overridable via settings
static constexpr float kDefaultSelectionOpacity = 0.3f;
static constexpr float kDefaultResultOpacity = 1.0f;

static float getSelectionOpacity()
{
    return Settings::SettingsManager::get().getFloat("ocr.selection_opacity", kDefaultSelectionOpacity);
}
static float getResultOpacity()
{
    return Settings::SettingsManager::get().getFloat("ocr.result_opacity", kDefaultResultOpacity);
}

void drawOCR_UI()
{
    // Clean up any leftover OCR result popups from a previous capture
    destroyOcrPopups();

    // Always disable passthrough so mouse events reach the overlay,
    // regardless of whether the window was already visible.
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwRestoreWindow(overlayWindow);
    }

    GLFWmonitor *monitor = getMonitorAtCursor();
    const GLFWvidmode *mode = glfwGetVideoMode(monitor);
    int monX = 0, monY = 0;
    glfwGetMonitorPos(monitor, &monX, &monY);

    glViewport(0, 0, mode->width, mode->height);
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    glfwSetWindowPos(overlayWindow, monX, monY);
    glfwSetWindowSize(overlayWindow, mode->width - 1, mode->height - 1);
    glfwSetWindowOpacity(overlayWindow, getSelectionOpacity());

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    if (selection_started)
    {
        auto *draw_list = ImGui::GetForegroundDrawList();
        draw_list->AddRect(ImVec2(initial_x, initial_y), ImVec2(current_x, current_y), IM_COL32(0, 255, 0, 255), 0.0f, 0, 2.0f);
    }

#ifdef KAIWA_HAS_PADDLEOCR
    // Show OCR engine status indicator
    {
        auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
        const char *statusText = nullptr;
        ImU32 statusColor = IM_COL32(200, 200, 200, 180);

        if (ocrMgr.isProcessing())
        {
            statusText = "Recognizing...";
            statusColor = IM_COL32(255, 255, 100, 220);
        }
        else if (!ocrMgr.isReady())
        {
            statusText = "OCR unavailable";
            statusColor = IM_COL32(255, 100, 100, 220);
        }

        if (statusText)
        {
            auto *draw_list = ImGui::GetForegroundDrawList();
            ImVec2 textPos(10.f, 10.f);
            draw_list->AddText(textPos, statusColor, statusText);
        }
    }
#endif

    ImGui::Render();

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

// Cached OCR result for persistent overlay rendering
#ifdef KAIWA_HAS_PADDLEOCR
static Kaiwa::OCR::OCREngineResult cachedOcrResult;
static Kaiwa::OCR::OCRManager::CaptureRegion cachedOcrRegion{};
static bool hasCachedOcrResult = false;
#endif

// ── Native OCR result popup windows ─────────────────────────────────

struct OcrPopupUserData
{
    std::string text;
    std::wstring wtext;
    bool vertical;
    HFONT hFont;
    HWND hEdit;      // child EDIT control for selectable text
    HBRUSH hBgBrush; // dark background brush
};

static std::vector<HWND> g_ocrPopups;
static const wchar_t *OCR_POPUP_CLASSW = L"KaiwaOcrPopup";
static bool g_ocrPopupRegistered = false;
#ifndef KAIWA_HAS_PADDLEOCR
static std::string g_lastLegacyResultId;
#endif

static std::wstring utf8ToWide(const std::string &s)
{
    if (s.empty())
        return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring ws(len, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), ws.data(), len);
    return ws;
}

static std::string wideToUtf8(const std::wstring &ws)
{
    if (ws.empty())
        return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    std::string s(len, 0);
    WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(ws.size()), s.data(), len, nullptr, nullptr);
    return s;
}

// Get selected text from an EDIT control, or the full text if nothing is selected
static std::string getEditSelectedText(HWND hEdit)
{
    DWORD selStart = 0, selEnd = 0;
    SendMessageW(hEdit, EM_GETSEL, reinterpret_cast<WPARAM>(&selStart), reinterpret_cast<LPARAM>(&selEnd));
    int textLen = GetWindowTextLengthW(hEdit);
    if (textLen <= 0)
        return {};
    std::wstring buf(textLen + 1, 0);
    GetWindowTextW(hEdit, buf.data(), textLen + 1);
    buf.resize(textLen);
    if (selStart != selEnd && selEnd <= static_cast<DWORD>(textLen))
    {
        return wideToUtf8(buf.substr(selStart, selEnd - selStart));
    }
    return wideToUtf8(buf);
}

// Subclass proc for the EDIT control to intercept Enter/Shift+C (send snippet) and Escape
static LRESULT CALLBACK EditSubclassProc(HWND hEdit, UINT msg, WPARAM wParam, LPARAM lParam,
                                         UINT_PTR /*uIdSubclass*/, DWORD_PTR dwRefData)
{
    auto *data = reinterpret_cast<OcrPopupUserData *>(dwRefData);
    if (msg == WM_KEYDOWN)
    {
        if (wParam == VK_ESCAPE)
        {
            if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
            {
                SnippetProcessor::get().clearSnippet();
                kaiwaCurrentMode.store(KaiwaMode::OCR_result, std::memory_order_relaxed);
            }
            else
            {
                kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
            }
            return 0;
        }
        if (wParam == VK_RETURN && data)
        {
            LOG_DEBUG("Enter on OCR popup: {}\n", data->text);
            std::string snippetCopy = data->text;
            std::thread([snippetCopy]()
                        { SnippetProcessor::get().addSnippet(snippetCopy); })
                .detach();
            return 0;
        }
        // Shift+C: look up selected text (or full text) in word info
        if (wParam == 'C' && (GetKeyState(VK_SHIFT) & 0x8000) && !(GetKeyState(VK_CONTROL) & 0x8000))
        {
            std::string selected = getEditSelectedText(hEdit);
            if (!selected.empty())
            {
                LOG_DEBUG("Shift+C word info: {}\n", selected);
                std::thread([selected]()
                            { SnippetProcessor::get().addSnippet(selected); })
                    .detach();
                kaiwaCurrentMode.store(KaiwaMode::Lookup, std::memory_order_relaxed);
            }
            return 0;
        }
    }
    // Let the EDIT handle everything else (selection, Ctrl+C, etc.)
    return DefSubclassProc(hEdit, msg, wParam, lParam);
}

static LRESULT CALLBACK OcrPopupProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    auto *data = reinterpret_cast<OcrPopupUserData *>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    switch (msg)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc;
        GetClientRect(hWnd, &rc);

        // Green border
        HPEN pen = CreatePen(PS_SOLID, 2, RGB(0, 255, 100));
        HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
        HBRUSH oldBr = static_cast<HBRUSH>(SelectObject(hdc, GetStockObject(NULL_BRUSH)));
        Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPen);
        DeleteObject(pen);

        EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
    {
        // Dark background + white text for the child EDIT control
        HDC hdcEdit = reinterpret_cast<HDC>(wParam);
        SetTextColor(hdcEdit, RGB(255, 255, 255));
        SetBkColor(hdcEdit, RGB(20, 20, 20));
        if (data && data->hBgBrush)
            return reinterpret_cast<LRESULT>(data->hBgBrush);
        return reinterpret_cast<LRESULT>(GetStockObject(BLACK_BRUSH));
    }
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN:
    {
        // Click on the border area (outside EDIT) → send snippet
        if (data)
        {
            LOG_DEBUG("Clicked OCR popup: {}\n", data->text);
            std::string snippetCopy = data->text;
            std::thread([snippetCopy]()
                        { SnippetProcessor::get().addSnippet(snippetCopy); })
                .detach();
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE)
        {
            if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
            {
                SnippetProcessor::get().clearSnippet();
                kaiwaCurrentMode.store(KaiwaMode::OCR_result, std::memory_order_relaxed);
            }
            else
            {
                kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
            }
            return 0;
        }
        break;
    case WM_NCDESTROY:
        if (data)
        {
            if (data->hFont)
                DeleteObject(data->hFont);
            if (data->hBgBrush)
                DeleteObject(data->hBgBrush);
            // hEdit is a child and destroyed automatically
            delete data;
            SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0);
        }
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static void registerOcrPopupClass()
{
    if (g_ocrPopupRegistered)
        return;
    WNDCLASSEXW wc = {sizeof(WNDCLASSEXW)};
    wc.lpfnWndProc = OcrPopupProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = OCR_POPUP_CLASSW;
    RegisterClassExW(&wc);
    g_ocrPopupRegistered = true;
}

bool hasOcrPopups()
{
    return !g_ocrPopups.empty();
}

void destroyOcrPopups()
{
    for (HWND hw : g_ocrPopups)
    {
        DestroyWindow(hw);
    }
    g_ocrPopups.clear();
#ifdef KAIWA_HAS_PADDLEOCR
    hasCachedOcrResult = false;
#else
    g_lastLegacyResultId.clear();
#endif
}

static HWND createOcrPopup(int x, int y, int w, int h,
                           const std::string &text, bool vertical)
{
    registerOcrPopupClass();

    auto *data = new OcrPopupUserData();
    data->text = text;
    data->vertical = vertical;

    if (vertical)
    {
        data->wtext = utf8ToWide(verticalizeText(text));
    }
    else
    {
        data->wtext = utf8ToWide(text);
    }

    // Compute font height to fit the box
    int nChars = utf8CharCount(text.c_str());
    int fontH;
    if (vertical)
    {
        // Each char must fit in width, all chars stack in height
        int byW = w * 85 / 100;
        int byH = (nChars > 0) ? h * 85 / 100 / nChars : h;
        fontH = (std::min)(byW, byH);
    }
    else
    {
        // CJK chars are roughly square, so width per char ≈ fontH
        int byH = h * 80 / 100;
        int byW = (nChars > 0) ? w * 95 / 100 / nChars : h;
        fontH = (std::min)(byH, byW);
    }
    if (fontH < 8)
        fontH = 8;

    data->hFont = CreateFontW(
        fontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
        L"Noto Sans JP");

    data->hBgBrush = CreateSolidBrush(RGB(20, 20, 20));
    data->hEdit = nullptr;

    HWND hw = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        OCR_POPUP_CLASSW, L"",
        WS_POPUP | WS_VISIBLE,
        x, y, w, h,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);

    if (hw)
    {
        SetWindowLongPtrW(hw, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data));
        // Semi-transparent popup (200/255 ≈ 78% opaque)
        SetLayeredWindowAttributes(hw, 0, 200, LWA_ALPHA);

        // Create a child EDIT control filling the interior (with border padding)
        constexpr int kBorder = 3;
        DWORD editStyle = WS_CHILD | WS_VISIBLE | ES_READONLY | ES_CENTER;
        if (vertical)
        {
            editStyle |= ES_MULTILINE;
        }
        HWND hEdit = CreateWindowExW(
            0, L"EDIT", data->wtext.c_str(),
            editStyle,
            kBorder, kBorder, w - kBorder * 2, h - kBorder * 2,
            hw, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (hEdit)
        {
            data->hEdit = hEdit;
            SendMessageW(hEdit, WM_SETFONT, reinterpret_cast<WPARAM>(data->hFont), TRUE);
            // Subclass EDIT to handle ESC / Enter
            SetWindowSubclass(hEdit, EditSubclassProc, 1,
                              reinterpret_cast<DWORD_PTR>(data));
        }

        g_ocrPopups.push_back(hw);
    }
    else
    {
        if (data->hFont)
            DeleteObject(data->hFont);
        if (data->hBgBrush)
            DeleteObject(data->hBgBrush);
        delete data;
    }

    return hw;
}

// Helper: compute bounding box and create a popup for one OCR item
static void createPopupFromBox(float originX, float originY,
                               float p0x, float p0y, float p1x, float p1y,
                               float p2x, float p2y, float p3x, float p3y,
                               const std::string &text)
{
    float left = (std::min)({p0x, p1x, p2x, p3x}) + originX;
    float top = (std::min)({p0y, p1y, p2y, p3y}) + originY;
    float right = (std::max)({p0x, p1x, p2x, p3x}) + originX;
    float bottom = (std::max)({p0y, p1y, p2y, p3y}) + originY;

    constexpr float kBoxPad = 4.0f;
    left -= kBoxPad;
    top -= kBoxPad;
    right += kBoxPad;
    bottom += kBoxPad;

    int w = static_cast<int>(right - left);
    int h = static_cast<int>(bottom - top);
    if (w <= 0 || h <= 0)
        return;

    int numChars = utf8CharCount(text.c_str());
    bool isVertical = (h > w * 1.5f) && (numChars >= 2);

    createOcrPopup(static_cast<int>(left), static_cast<int>(top), w, h, text, isVertical);
}

void drawOCR_Results()
{
    // Hide the overlay — native popup windows handle the display
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE)
    {
        glfwSetWindowOpacity(overlayWindow, 0.0f);
    }

#ifdef KAIWA_HAS_PADDLEOCR
    auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
    if (ocrMgr.hasResult())
    {
        // Destroy old popups before showing new results
        destroyOcrPopups();

        cachedOcrRegion = ocrMgr.lastCaptureRegion();
        cachedOcrResult = ocrMgr.popResult();
        hasCachedOcrResult = true;

        LOG_INFO("[OCR] Region origin: ({:.0f}, {:.0f})  size: {:.0f}x{:.0f}\n",
                 cachedOcrRegion.x, cachedOcrRegion.y,
                 cachedOcrRegion.w, cachedOcrRegion.h);

        for (size_t i = 0; i < cachedOcrResult.items.size(); ++i)
        {
            const auto &item = cachedOcrResult.items[i];
            if (item.confidence < 0.3f)
                continue;
            if (item.polygon.size() < 4)
                continue;

            LOG_INFO("[OCR] Box[{}] text: {}\n", i, item.text);

            createPopupFromBox(
                static_cast<float>(cachedOcrRegion.x),
                static_cast<float>(cachedOcrRegion.y),
                item.polygon[0].x, item.polygon[0].y,
                item.polygon[1].x, item.polygon[1].y,
                item.polygon[2].x, item.polygon[2].y,
                item.polygon[3].x, item.polygon[3].y,
                item.text);
        }

        // Focus the first popup so it can receive ESC
        if (!g_ocrPopups.empty())
        {
            SetForegroundWindow(g_ocrPopups[0]);
            SetFocus(g_ocrPopups[0]);
        }
    }
#else
    OCRProcessor &ocrProcessor = OCRProcessor::get();
    OCRResult result = ocrProcessor.getResult();
    if (!result.id.empty() && result.id != g_lastLegacyResultId)
    {
        destroyOcrPopups();
        g_lastLegacyResultId = result.id;

        for (size_t i = 0; i < result.results.size(); ++i)
        {
            const auto &item = result.results[i];
            if (item.confidence < 0.3f)
                continue;
            if (item.box.size() < 4)
                continue;

            createPopupFromBox(
                static_cast<float>(result.request.initial_x),
                static_cast<float>(result.request.initial_y),
                item.box[0].x, item.box[0].y,
                item.box[1].x, item.box[1].y,
                item.box[2].x, item.box[2].y,
                item.box[3].x, item.box[3].y,
                item.text);
        }

        if (!g_ocrPopups.empty())
        {
            SetForegroundWindow(g_ocrPopups[0]);
            SetFocus(g_ocrPopups[0]);
        }
    }
#endif
}
