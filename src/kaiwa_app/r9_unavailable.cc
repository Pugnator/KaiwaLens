/// @file r9_unavailable.cc
/// @brief The focus tour's windows and the practice page off Windows,
/// until spec 026 T079-T080 rewrite them on GLFW + ImGui (research R9).
///
/// focus_layer.cc and practice_page.cc paint native Windows windows with
/// GDI. Here nothing is shown and the log says why, once: the tour cannot
/// light anything it cannot draw, and a practice page that does not open
/// is reported as not open, never as open.

#include "focus_layer.hpp"
#include "practice_page.hpp"

#include "logger/log.hpp"

#include <algorithm>

namespace
{
void sayOnce(bool &said, const char *what)
{
    if (!said)
    {
        said = true;
        LOG_INFO("{} is not available on this system yet (spec 026 T079-T080)\n", what);
    }
}
bool g_saidLayer = false;
bool g_saidPage = false;
} // namespace

namespace FocusLayer
{
Tour::Size measureCaption(const CaptionView &, int width, unsigned)
{
    // Nothing is drawn, so nothing is measured: the size the layout asked for.
    return Tour::Size{std::max(width, 0), 0};
}

void show(const Tour::Rect &, const std::optional<Tour::Rect> &, const Tour::Rect &, const CaptionView &, unsigned,
          bool)
{
    sayOnce(g_saidLayer, "The focus tour's dim and caption");
}

void hide()
{
}

void raise()
{
}

Action takeAction()
{
    return Action::None;
}

void refreshText()
{
}

void shutdown()
{
}
} // namespace FocusLayer

namespace PracticePage
{
void open()
{
    sayOnce(g_saidPage, "The practice page");
}

bool isOpen()
{
    return false;
}

void close()
{
}

void refreshText()
{
}

void shutdown()
{
}
} // namespace PracticePage
