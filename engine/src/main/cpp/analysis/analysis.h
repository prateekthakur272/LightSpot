// Image analysis that suggests edits: "Auto" tuning and horizon levelling. Both work on a small proxy of the
// image (about 256-512 px), so they take a few milliseconds even for a 48 MP photo.
#pragma once

#include "graph/preset.h"
#include "image/image.h"

namespace lightspot {

// Which kinds of correction "Auto" may propose (Lightroom has a button for each).
struct AutoOptions {
  bool tone = true;          // exposure and tone (contrast, highlights, shadows, whites, blacks)
  bool whiteBalance = true;  // temperature and tint, from the neutral-looking parts of the picture
  bool color = true;         // vibrance
  bool dehaze = true;        // dehaze, when the picture looks hazy
};

// A conservative "Auto" correction as a preset: white balance (only for a clear cast), exposure, dehaze (only when hazy),
// tone and vibrance. Apply it with applyPreset() at any strength. Percentile based: it brings the median to a pleasant
// level, opens crushed shadows, recovers clipped highlights and stretches a flat tonal range; a well-exposed, clean,
// neutral picture gets an (almost) empty preset.
Result<Preset> suggestAutoEnhance(const Image& image, const AutoOptions& options = {});

struct HorizonResult {
  bool found = false;
  float angleDegrees = 0;  // the "straighten" angle (clockwise positive) that levels the picture
  float confidence = 0;    // 0..1: share of strong edges that agree on the tilt
};
// Looks for the dominant near-horizontal / near-vertical edge direction within +-20 degrees of the axes.
// `found` is false when there are too few edges or no direction stands out (landscapes of foliage, textures).
Result<HorizonResult> detectHorizon(const Image& image);

}  // namespace lightspot
