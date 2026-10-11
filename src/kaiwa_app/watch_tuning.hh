#pragma once
void drawWatchReadingControls();
void requestWatchTuningDismissHotkey(bool enable);
namespace KaiwaUI::WatchTuning
{
void toggle();
void frame();
void close();
bool visible();
bool foreground();
void suspendCapture(bool pending);
void shutdown();
} // namespace KaiwaUI::WatchTuning
