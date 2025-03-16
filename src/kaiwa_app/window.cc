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

double popup_cp_x = 0;
double popup_cp_y = 0;
std::atomic<bool> running(true);
GLFWwindow *screenOverlay;
GLFWwindow *textOverlay;
GLFWwindow *popupWindow;
std::map<std::string, OCRRequest> ocrids;

void cursor_position_callback(GLFWwindow *window, double x, double y)
{
  if (selection_started)
  {
    current_x = x;
    current_y = y;
  }
}

void mouse_button_callback(GLFWwindow *window, int button, int action, int mods)
{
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

    HBITMAP bitmap = take_screenshot(initial_x, initial_y, x - initial_x, y - initial_y);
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

void popup_cursor_position_callback(GLFWwindow *window, double x, double y)
{
  if (popup_moving)
  {
    int w_posx, w_posy;
    glfwGetWindowPos(window, &w_posx, &w_posy);
    glfwSetWindowPos(window, floor(x) - popup_cp_x + w_posx, floor(y) - popup_cp_y + w_posy);
  }
}

void popup_mouse_button_callback(GLFWwindow *window, int button, int action, int mods)
{
  if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS)
  {
    popup_moving = true;
    double x, y;
    glfwGetCursorPos(window, &x, &y);
    popup_cp_x = floor(x);
    popup_cp_y = floor(y);
  }
  if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_RELEASE)
  {
    popup_moving = false;
  }
}

void keystroke_callback(GLFWwindow *window, int key, int scancode, int action, int mods)
{
  if (key == GLFW_KEY_LEFT_SHIFT && action == GLFW_PRESS)
  {
    LOG_DEBUG("Shift pressed\n");
  }
  if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
  {
    LOG_DEBUG("Exiting application\n");
    running = false;
    glfwSetWindowShouldClose(screenOverlay, GLFW_TRUE);
    glfwSetWindowShouldClose(textOverlay, GLFW_TRUE);
    if (popupWindow)
      glfwSetWindowShouldClose(popupWindow, GLFW_TRUE);
  }
}

void popup_keystroke_callback(GLFWwindow *window, int key, int scancode, int action, int mods)
{
  if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
  {
    LOG_DEBUG("Exiting popup\n");
    glfwSetWindowShouldClose(window, GLFW_TRUE);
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

HBITMAP take_screenshot(double x, double y, double width, double height)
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

void save_image_to_file(const std::vector<BYTE> &imageData, const std::string &filename)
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
  glfwSetWindowAttrib(win, GLFW_RESIZABLE, GLFW_FALSE);
  glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_FALSE);
  // glfwSetWindowAttrib(window, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
  glfwSetCursorPosCallback(win, cursor_position_callback);
  glfwSetMouseButtonCallback(win, mouse_button_callback);
  glfwSetKeyCallback(win, keystroke_callback);
  glfwSetWindowPos(win, 0, 0);
  SetForegroundWindow(glfwGetWin32Window(win));
  return win;
}

GLFWwindow *captureTextOverlayInit()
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
  glfwSetWindowOpacity(win, 0.1f);

  glfwSetWindowAttrib(win, GLFW_FLOATING, GLFW_TRUE);
  glfwSetWindowAttrib(win, GLFW_RESIZABLE, GLFW_FALSE);
  glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_FALSE);
  glfwSetWindowAttrib(win, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
  glfwSetCursorPosCallback(win, cursor_position_callback);
  // glfwSetMouseButtonCallback(win, mouse_button_callback);
  glfwSetKeyCallback(win, keystroke_callback);
  glfwSetWindowPos(win, 0, 0);
  return win;
}

GLFWwindow *createPopUp()
{
  GLFWmonitor *display = glfwGetPrimaryMonitor();
  GLFWwindow *win = glfwCreateWindow(400, 400, "KaiwaLens", nullptr, nullptr);
  if (!win)
  {
    glfwTerminate();
    return nullptr;
  }

  glfwMakeContextCurrent(win);

  // Set black background
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  glfwSwapBuffers(win);

  glfwSetWindowAttrib(win, GLFW_FLOATING, GLFW_TRUE);
  glfwSetWindowAttrib(win, GLFW_RESIZABLE, GLFW_TRUE);
  glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_FALSE);
  glfwSetWindowAttrib(win, GLFW_FOCUS_ON_SHOW, GLFW_TRUE);
  glfwSetKeyCallback(win, popup_keystroke_callback);
  glfwSetMouseButtonCallback(win, popup_mouse_button_callback);
  glfwSetCursorPosCallback(win, popup_cursor_position_callback);
  double xpos, ypos;
  glfwGetCursorPos(win, &xpos, &ypos);
  glfwSetWindowPos(win, xpos, ypos);
  glfwFocusWindow(win);
  ShowWindow(glfwGetWin32Window(win), SW_RESTORE);
  SetForegroundWindow(glfwGetWin32Window(win));

  HICON hIcon = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(AppIcon));
  SendMessage(glfwGetWin32Window(win), WM_SETICON, ICON_SMALL, (LPARAM)hIcon);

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
