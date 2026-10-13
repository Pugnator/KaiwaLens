#pragma once
void drawWatchReadingControls();
/// Hear's own settings, in the same window while Hear is on (spec 066).
void drawHearControls();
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
