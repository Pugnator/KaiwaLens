/// @file capture_mapping.hh
/// @brief Where a desktop rectangle lies in a monitor's captured image
/// (spec 026 T068, research R4).
///
/// A portal stream is one monitor in physical pixels; the selection is in
/// desktop coordinates, which under XWayland are logical, or logical times
/// a scale, depending on the compositor's mode. Nothing here reads that
/// mode: the mapping is proportional, from the monitor's desktop rectangle
/// to the image's size, which is right in every mode as long as the image
/// is that one monitor.
#pragma once

#include "kaiwa/platform/capture.hh"

namespace Kaiwa::Platform
{

/// The part of an image of @p monitor (whose pixels are @p imageWidth by
/// @p imageHeight) that shows @p area; empty when @p area lies outside
/// @p monitor. Edges round outward, so the whole selection is inside.
Rect mapAreaToImage(const Rect &area, const Rect &monitor, int imageWidth, int imageHeight);

/// The desktop rectangle that image rectangle @p pixels shows, the inverse.
Rect mapImageToArea(const Rect &pixels, const Rect &monitor, int imageWidth, int imageHeight);

/// Physical pixels per desktop unit of @p monitor's image, horizontally.
float imageScale(const Rect &monitor, int imageWidth);

} // namespace Kaiwa::Platform
