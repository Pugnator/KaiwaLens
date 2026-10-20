#pragma once
#include "reading_strip_window.hh"
#include <string>
#include <vector>

namespace KaiwaUI::Watch
{
struct Observation
{
    std::string text;
    std::vector<Strip::SourceLine> sourceLines;
    float glyphSize = 0;
};
struct StabilityPolicy
{
    int confirmations = 2;
    double holdSeconds = 0.3;
    double blankSeconds = 0.6;
    double staleSeconds = 2.0;
    float smoothing = 0.75f;
    float deadband = 2.0f;
    /// Text that appears where nothing was shown is accepted at the first
    /// sight of it; only a replacement of text already shown waits for
    /// confirmations. The learner sees the readings one capture sooner, and a
    /// misread of that first capture is corrected by the next ones.
    bool showFirstAtOnce = false;
};
/// Whether two readings are the same line give or take a misread character:
/// at least 70% of the longer one's characters are in both. Reading the same
/// subtitle again over a moving picture often differs in one or two glyphs.
bool sameLine(const std::string &a, const std::string &b);

class Stability
{
  public:
    bool observe(Observation next, double now, const StabilityPolicy &policy);
    bool pending() const;
    /// Last observation was blank; retain text for recovery but hide helpers.
    bool missing() const;
    bool stale(double now, double lifetime) const;
    const Observation &current() const;
    void reset();

  private:
    Observation accepted_;
    Observation candidate_;
    bool initialized_ = false;
    bool missing_ = false;
    int confirmations_ = 0;
    double candidateSince_ = 0;
    double unconfirmedSince_ = 0;
};
} // namespace KaiwaUI::Watch
