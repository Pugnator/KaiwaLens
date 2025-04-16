#include "kaiwa_app.hpp"

#include <fstream>
#include <iostream>
#include "rc.hpp"
#include <gdiplus.h>
#include <oleacc.h>
#include <UIAutomation.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include "glad/glad.h"
#include <nlohmann/json.hpp>
#include "logger/log.hpp"

bool selection_started = false;
bool popup_moving = false;
double initial_x = 0;
double initial_y = 0;
double current_x = 0;
double current_y = 0;

std::atomic<bool> isAppRunning(true);
GLFWwindow *overlayWindow;
KaiwaMode kaiwaCurrentMode = KaiwaMode::Idle;
std::map<std::string, OCRRequest> ocrids;

void overlayWindowFocusCb(GLFWwindow *window, int focused)
{

  // else keep focus on the overlay window
  if (!focused)
  {
    LOG_DEBUG("Overlay window lost focus\n");
  }
  else
  {
    LOG_DEBUG("Overlay window gained focus\n");
  }
}

void captureOverlayCursorPositionCb(GLFWwindow *window, double x, double y)
{
  if (selection_started)
  {
    current_x = x;
    current_y = y;
  }
}

void getGlobalMousePosX(GLFWwindow *window, double *x, double *y)
{
  double relativeCursorX = 0.0;
  double relativeCursorY = 0.0;
  glfwGetCursorPos(window, &relativeCursorX, &relativeCursorY);
  int windowTopLeftX = 0;
  int windowTopLeftY = 0;
  glfwGetWindowPos(window, &windowTopLeftX, &windowTopLeftY);
  *x = windowTopLeftX + static_cast<int>(std::floor(relativeCursorX));
  *y = windowTopLeftY + static_cast<int>(std::floor(relativeCursorY));
}

void captureOverlayMouseButtonCb(GLFWwindow *window, int button, int action, int mods)
{
  if (kaiwaCurrentMode != KaiwaMode::OCR)
  {
    return;
  }

  if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS)
  {
    glfwGetCursorPos(window, &initial_x, &initial_y);
    current_x = initial_x;
    current_y = initial_y;
    selection_started = true;
  }
  if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_RELEASE)
  {
    selection_started = false;
    double x, y;
    glfwGetCursorPos(window, &x, &y);
    if (x - initial_x < 10 || y - initial_y < 10)
    {
      return;
    }

    HBITMAP bitmap = takeScreenshot(initial_x, initial_y, x - initial_x, y - initial_y);
    CLSID pngClsid = GetEncoderClsid(L"image/png");
    std::vector<BYTE> imageData = HBITMAPToByteArray(bitmap, &pngClsid);
    LOG_DEBUG("Image size: {}\n", imageData.size());
    nlohmann::json response = http_post_image("http://localhost:6868/ocr", imageData);
    if (response.empty())
    {
      LOG_DEBUG("Empty response\n");
      return;
    }

    if (response.contains("id"))
    {
      ocrids[response["id"].get<std::string>().c_str()] = {imageData, initial_x, initial_y, x - initial_x, y - initial_y, true};
      LOG_DEBUG("Response: {}\n", response.dump());
    }

    DeleteObject(bitmap);
    MinimizeToTray(glfwGetWin32Window(window));
  }
}

void captureOverlayKeystrokeCb(GLFWwindow *window, int key, int scancode, int action, int mods)
{
  if (key == GLFW_KEY_LEFT_SHIFT && action == GLFW_PRESS)
  {
    LOG_DEBUG("Shift pressed\n");
  }

  if (key == GLFW_KEY_F10 && action == GLFW_PRESS)
  {
    LOG_DEBUG("Exiting application\n");
    isAppRunning = false;
    glfwSetWindowShouldClose(overlayWindow, GLFW_TRUE);
  }

  if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
  {
    LOG_DEBUG("Closing popup window\n");
    kaiwaCurrentMode = KaiwaMode::Idle;
  }
}

std::vector<BYTE> HBITMAPToByteArray(HBITMAP hBitmap, const CLSID *format)
{
  std::vector<BYTE> buffer;
  Gdiplus::GdiplusStartupInput gdiplusStartupInput;
  ULONG_PTR gdiplusToken;
  Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr);

  Gdiplus::Bitmap bitmap(hBitmap, nullptr);
  IStream *stream = nullptr;
  CreateStreamOnHGlobal(nullptr, TRUE, &stream);

  bitmap.Save(stream, format, nullptr);

  // Copy stream content to byte array
  STATSTG statstg;
  stream->Stat(&statstg, STATFLAG_NONAME);
  ULONG size = statstg.cbSize.LowPart;
  buffer.resize(size);

  LARGE_INTEGER liZero = {};
  stream->Seek(liZero, STREAM_SEEK_SET, nullptr);
  stream->Read(buffer.data(), size, nullptr);

  stream->Release();
  Gdiplus::GdiplusShutdown(gdiplusToken);
  return buffer;
}

CLSID GetEncoderClsid(const wchar_t *format)
{
  UINT num = 0, size = 0;
  Gdiplus::GetImageEncodersSize(&num, &size);
  if (size == 0)
    return CLSID();

  std::vector<BYTE> buffer(size);
  Gdiplus::ImageCodecInfo *pEncoders = reinterpret_cast<Gdiplus::ImageCodecInfo *>(buffer.data());
  Gdiplus::GetImageEncoders(num, size, pEncoders);

  for (UINT i = 0; i < num; i++)
  {
    if (wcscmp(pEncoders[i].MimeType, format) == 0)
    {
      return pEncoders[i].Clsid;
    }
  }
  return CLSID();
}

HBITMAP takeScreenshot(double x, double y, double width, double height)
{
  HDC hScreenDC = GetDC(nullptr);
  HDC hMemoryDC = CreateCompatibleDC(hScreenDC);
  HBITMAP hBitmap = CreateCompatibleBitmap(hScreenDC, width, height);
  HBITMAP hOldBitmap = static_cast<HBITMAP>(SelectObject(hMemoryDC, hBitmap));
  BitBlt(hMemoryDC, 0, 0, width, height, hScreenDC, x, y, SRCCOPY);
  hBitmap = static_cast<HBITMAP>(SelectObject(hMemoryDC, hOldBitmap));
  SelectObject(hMemoryDC, hBitmap);
  DeleteDC(hMemoryDC);
  ReleaseDC(NULL, hScreenDC);
  return hBitmap;
}

void saveImage2File(const std::vector<BYTE> &imageData, const std::string &filename)
{
  std::ofstream file(filename, std::ios::binary);
  if (file)
  {
    file.write(reinterpret_cast<const char *>(imageData.data()), imageData.size());
    file.close();
    LOG_DEBUG("Image saved to {}\n", filename.c_str());
  }
  else
  {
    LOG_DEBUG("Failed to save image to {}\n", filename.c_str());
  }
}

GLFWwindow *captureOverlayInit()
{
  GLFWmonitor *display = glfwGetPrimaryMonitor();
  // glfwGetMonitors(&count)
  const GLFWvidmode *mode = glfwGetVideoMode(display);

  GLFWwindow *win = glfwCreateWindow(mode->width, mode->height, "KaiwaLens", nullptr, nullptr);
  if (!win)
  {
    glfwTerminate();
    return nullptr;
  }

  glfwMakeContextCurrent(win);
  glfwSetWindowOpacity(win, 0.3f);

  glfwSetWindowAttrib(win, GLFW_FLOATING, GLFW_TRUE);
  glfwSetWindowAttrib(win, GLFW_RESIZABLE, GLFW_TRUE);
  glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_FALSE);
  glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
  // glfwSetWindowAttrib(window, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
  glfwSetCursorPosCallback(win, captureOverlayCursorPositionCb);
  glfwSetMouseButtonCallback(win, captureOverlayMouseButtonCb);
  glfwSetWindowFocusCallback(win, overlayWindowFocusCb);
  glfwSetCursorEnterCallback(win, overlayWindowFocusCb);
  glfwSetKeyCallback(win, captureOverlayKeystrokeCb);
  glfwSetWindowPos(win, 0, 0);
  glfwFocusWindow(win);
  return win;
}

HWND CreateHiddenWindow()
{
  const char *className = "HiddenTrayWindowClass";
  WNDCLASSEX wcex = {sizeof(WNDCLASSEX)};
  wcex.style = CS_HREDRAW | CS_VREDRAW;
  wcex.lpfnWndProc = WindowProc;
  wcex.hInstance = GetModuleHandle(NULL);
  wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
  wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
  wcex.lpszClassName = className;

  if (!RegisterClassEx(&wcex))
  {
    MessageBox(NULL, "Window registration failed.", "Error", MB_OK | MB_ICONERROR);
    return NULL;
  }

  HWND hWnd = CreateWindowEx(0, className, "Hidden Window", WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT, 300, 200, NULL, NULL,
                             GetModuleHandle(NULL), NULL);
  return hWnd;
}
