#pragma once
#include "windows.h"
#include <vector>
#include <string>
#include <shared_mutex>
#include <atomic>
#include <nlohmann/json.hpp>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

//__declspec(dllimport) int call_ocr();

extern bool selection_started;
extern double initial_x;
extern double initial_y;
extern double current_x;
extern double current_y;

enum class KaiwaMode
{
  Idle,
  OCR,
  OCR_result,
  Lookup,
  Dictionary,
  Settings,
  GrammarAnalysis,
  AnkiDeckBrowser,
  KotobaBattle,
  WatchSelect, ///< Selecting the region for watch mode (rubber-band UI).
  Watch        ///< Watch mode armed: region is re-captured and re-OCR'd on change.
};

extern std::atomic<KaiwaMode> kaiwaCurrentMode;

/// Mode ESC returns to when leaving Lookup: OCR_result normally, Watch when the
/// word info was opened from a watch-mode popup (so watching resumes).
extern std::atomic<KaiwaMode> kaiwaLookupReturnMode;

extern NOTIFYICONDATA nid;

#define WM_TRAYICON (WM_USER + 1)
#define ID_TRAYICON 1
#define HOTKEY_CAPTURE_SCREEN 1
#define HOTKEY_DICTIONARY 3
#define HOTKEY_GRAMMAR 4
#define HOTKEY_WATCH 5

extern std::atomic<bool> isAppRunning;
extern HWND mainHhiddenWindow;
extern GLFWwindow *overlayWindow;

void getGlobalMousePosX(GLFWwindow *window, double *x, double *y);

/// Return the GLFW monitor that currently contains the mouse cursor.
/// Falls back to the primary monitor if detection fails.
GLFWmonitor *getMonitorAtCursor();

/// Centre a window of the given size on the monitor under the cursor.
void centerWindowOnCursorMonitor(GLFWwindow *window, int winW, int winH);

GLFWwindow *captureOverlayInit();
HWND CreateHiddenWindow();

void drawKaiwa_wordInfoWindow();
void drawKaiwa_dictionaryWindow();
void drawKaiwa_settingsWindow();
void drawKaiwa_grammarWindow();
void drawKaiwa_ankiDeckWindow();
void drawKaiwa_kotobaBattleWindow();
void drawKaiwa_appUpdatePrompt();
void startBackgroundUpdateCheck();
void triggerManualUpdateCheck();
void launchUpdaterAndExit();
bool startDictionaryUpdate();
void requestDictionaryUpdateCancel();
bool isDictionaryUpdateRunning();

struct DictionaryUpdateView
{
  bool running;
  bool cancelRequested;
  bool hasResult;
  bool success;
  int progress;
  std::string message;
};

DictionaryUpdateView getDictionaryUpdateView();
bool drawDictionaryUpdateContent(bool showCloseButton);
void drawOCR_UI();
void drawOCR_Results();
void destroyOcrPopups();
bool hasOcrPopups();

/// Consume a pending OCR result and (re)build the popup windows for it.
/// @param takeFocus foreground-activate the first popup so it receives ESC.
///   Pass false in watch mode — results refresh continuously and must never
///   pull focus away from the video being watched.
void presentOcrResult(bool takeFocus);

/// Watch mode (issue #273): remember the selected screen region and reset the
/// change detector; the per-frame tick then re-captures it on an interval.
void setWatchRegion(double x, double y, double w, double h);
void drawKaiwa_watchWindow();

/// Tokenize @p text and join the tokens with spaces for display in OCR popups.
/// Dictionary-backed and therefore too slow for the render thread — call it
/// from the OCR worker (see OCRManager::setResultPostProcessor).
std::string tokenizeForDisplay(const std::string &text);
void ocrWindowSector(double x, double y);
void systemHotkeyListener();

LRESULT CALLBACK WindowProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
void MinimizeToTray(HWND hWnd);
void RestoreFromTray(HWND hWnd);

nlohmann::json http_get_json(const std::string &url);
nlohmann::json http_post_image(const std::string &url, const std::vector<BYTE> &imageData);

std::vector<BYTE> HBITMAPToByteArray(HBITMAP hBitmap, const CLSID *format);
CLSID GetEncoderClsid(const wchar_t *format);
HBITMAP takeScreenshot(double x, double y, double width, double height);
void saveImage2File(const std::vector<BYTE> &imageData, const std::string &filename);

std::wstring getClipboardText();

void ocrProcessorThread();