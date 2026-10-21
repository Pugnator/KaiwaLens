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

#include <cstdint>
#include <vector>

namespace Kaiwa::Platform
{

/// The part of an image of @p monitor (whose pixels are @p imageWidth by
/// @p imageHeight) that shows @p area; empty when @p area lies outside
/// @p monitor. Edges round outward, so the whole selection is inside.
Rect mapAreaToImage(const Rect &area, const Rect &monitor, int32_t imageWidth, int32_t imageHeight);

/// The desktop rectangle that image rectangle @p pixels shows, the inverse.
Rect mapImageToArea(const Rect &pixels, const Rect &monitor, int32_t imageWidth, int32_t imageHeight);

/// Physical pixels per desktop unit of @p monitor's image, horizontally.
float imageScale(const Rect &monitor, int32_t imageWidth);

/// XWayland's coordinates and the portal's are not the same on a scaled
/// desktop: GNOME's native XWayland scaling gives X11 the logical layout
/// times a whole factor (1536x864 at 125% is an X root of 3072x1728), while
/// the ScreenCast streams report the logical rectangles. @p factor is the
/// X root's width over @p layout's (the streams' bounding box).
/// @p area (X11 coordinates) in the streams' logical ones, rounded outward.
Rect toLogical(const Rect &area, const Rect &layout, float factor);

/// @p area (logical) in X11 coordinates, rounded outward: the inverse.
Rect fromLogical(const Rect &area, const Rect &layout, float factor);

/// The rectangle that bounds every rectangle in @p rects with a size.
Rect boundingBox(const std::vector<Rect> &rects);

/// @p image resampled to @p width x @p height (bilinear), so one pixel is
/// one desktop unit again, as the application places what it reads.
Image resampled(const Image &image, int32_t width, int32_t height);

/// The pixels of @p region of @p out (already sized and allocated) taken from
/// @p image by the same bilinear rule as resampled(): what a change in a part
/// of @p image needs redone, and nothing else. @p region is clipped to @p out.
void resampleRegion(const Image &image, Image &out, const Rect &region);

} // namespace Kaiwa::Platform
