/**
 * @file practice_page.hpp
 * @brief Somewhere to practise reading (spec 023, FR-012, research R9).
 *
 * A newcomer rarely has Japanese on screen at the moment the tour asks for
 * some, and the old tour's capture step simply assumed they did. This is a
 * plain KaiwaLens window of large, cleanly rendered Japanese - the easiest
 * input the reader will ever get - that every capture step can be done
 * against. It reports itself to the tour as `practice.page`.
 */

#pragma once

namespace PracticePage
{

/// Show the page - created, restored or brought forward - centred on the
/// monitor under the pointer.
void open();

/// Open and not minimised.
bool isOpen();

void close();

/// Word the title and the page again, after a language switch.
void refreshText();

/// Once per frame, after the main window's: drawn while it is open, and
/// its close box answered (spec 026 T080 - it is an ImGui window now).
void frame();

/// Destroy it. At exit.
void shutdown();

} // namespace PracticePage
