/**
 * @file learn_screen.hpp
 * @brief The daily run of new words, as a screen of the game window.
 *
 * A view over Kotoba::Learn (nihongo/learn_run.hpp). The engine deals the
 * day, judges a guess and renders nothing; this file draws it and holds the
 * day's position: which cluster is open, which card is up, whether it has
 * been revealed. Nothing here decides what a word means.
 *
 * Hosted by the Kotoba Battle window the way the dashboard is: drawn in
 * place of the menu while active, returned from by its own Menu button.
 * The deal runs on a worker thread because it resolves thirty words
 * against JMdict and Tatoeba, which is seconds on a cold corpus, and a
 * blocked frame is what made the first word card slow and black (#328).
 */
#pragma once

#include <string>

namespace KaiwaUI::Learn
{

/// Where the run is. Exposed so a UI test can ask the screen rather than
/// wait on a label that may be state-dependent.
enum class Phase
{
    Start,      ///< Level and count chosen, nothing dealt.
    Dealing,    ///< The worker is resolving the day.
    Offer,      ///< Up to three clusters on the table, one to take.
    Encounter,  ///< A card is up, the guess box is open.
    Reveal,     ///< The card is answered; reading and meaning shown.
    Summary     ///< The day is met and saved.
};

/// Show the run in place of the menu. Loads what was met so far.
void open();
/// Leave the run. What was met today is saved; what was not dealt is not.
void close();
bool active();
Phase phase();
/// The word on the card that is up, or empty outside Encounter/Reveal.
std::string currentWord();

/// One frame of the screen. Call only while active().
void draw();

/// Where the met list lives. Tests point this at a scratch file so a run
/// driven by the harness never writes into the learner's real progress.
void setProgressPath(const std::string &path);

/// Join the worker. Call before the corpus goes away.
void shutdown();

} // namespace KaiwaUI::Learn
