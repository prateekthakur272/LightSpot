// Operation registry: maps an operation type to its schema and implementation.
//
// Node contract (architecture doc 6.3), as implemented today:
//   type/version     stable identifier + parameter schema version
//   normalize        validates, clamps and fills defaults -> canonical params
//                    (the canonical form is what feeds cache keys)
//   isIdentity       lets the renderer skip no-op nodes entirely
//   apply            pure function: immutable input -> new image of the same size
//                    (geometry operations excepted). `frame` tells it where the
//                    input sits inside the full image, so tiles render identically
//                    to the same region of the whole image.
//   halo             tiled export: how many extra pixels around the requested
//                    region apply() needs (0 / unset for per-pixel operations)
//   geometry         tiled export: operations that change size or move pixels
//                    describe how output regions map back to input regions
// Operations that set neither halo nor geometry must be strictly per-pixel
// (given the frame). tileable=false opts an operation out of tiled export; the
// exporter then falls back to whole-image rendering.
// Backends: CPU only for now; a GPU implementation will hang off the same def.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>

#include "base/json.h"
#include "image/image.h"
#include "image/lowpass.h"
#include "image/rect.h"

namespace lightspot {

struct TileGeometry {
  std::function<void(int inW, int inH, const Json& params, int& outW, int& outH)> outputSize;
  // Input rectangle (in input coordinates, clipped to the input) needed to produce `out`.
  std::function<Rect(const Rect& out, int inW, int inH, const Json& params)> inputRect;
  // `in` holds exactly the pixels of `inRect`; returns the pixels of `outRect`.
  std::function<Result<ImagePtr>(const ImagePtr& in, const Rect& inRect, const Rect& outRect, int inW, int inH,
                                 const Json& params)>
      apply;
};

struct OperationDef {
  std::string type;
  int version = 1;
  bool tileable = false;
  std::function<Result<Json>(const Json& params)> normalize;
  std::function<bool(const Json& normalized)> isIdentity;
  std::function<Result<ImagePtr>(const ImagePtr& in, const Json& normalized, const Frame& frame)> apply;
  std::function<int(const Json& normalized, int fullW, int fullH)> halo;  // optional
  std::optional<TileGeometry> geometry;                                    // optional
  // A source operation configures how the source is read (RAW development) instead
  // of transforming pixels: the renderer feeds its normalized parameters to
  // ImageSource::load*() and never calls apply().
  bool sourceOp = false;
  // Whole-image low-pass planes the operation reads (image/lowpass.h), in the order apply() asks for them.
  // An operation that lists planes needs no halo for them: tiled rendering supplies the planes through the Frame.
  std::function<std::vector<PlaneRequest>(const Json& normalized, int fullW, int fullH)> planes;  // optional
  // Parameters that applyPreset() must not interpolate towards their default at partial strength because their value is a
  // direction, not an amount (a hue angle: half of "teal" is not "yellow-green"). They keep the preset's value; the
  // strength still acts through the parameters that are amounts (the saturation of that hue).
  std::function<bool(const std::string& key)> presetHolds;  // optional
  // A different "no effect" value for a parameter when a preset is interpolated, if the operation's default is not the
  // neutral one: black-white defaults to mix 100 (fully monochrome) but a preset at strength 0 must keep the colour.
  std::function<std::optional<double>(const std::string& key)> presetNeutral;  // optional
  // Upgrades the parameters of an operation saved with an older `version` to the current schema. Whenever an operation's
  // output or parameters change meaning, raise `version` and describe how old documents map here: the golden-image test fails
  // if the output of an operation changes while its version stays the same. Applied when rendering and by migrateDocument().
  std::function<Json(const Json& params, int fromVersion)> migrate;  // optional
  // Extra working memory the operation allocates per pixel of its input while it runs (planes, accumulators), beyond the
  // images themselves. The tiled exporter adds it to its memory estimate so heavy filters get smaller tiles.
  int scratchBytesPerPixel = 0;
};

// Operations tied to one image's geometry or content: they cannot be part of a preset or nested
// in a `local` adjustment (which must keep the image size and be reusable across images).
inline bool isImageSpecificOp(const std::string& t) {
  return t == "orientation" || t == "crop" || t == "straighten" || t == "local" || t == "perspective" || t == "expand" ||
         t == "heal" || t == "red-eye";
}

class OperationRegistry {
 public:
  void add(OperationDef def) { defs_[def.type] = std::move(def); }
  const OperationDef* find(const std::string& type) const {
    auto it = defs_.find(type);
    return it == defs_.end() ? nullptr : &it->second;
  }
  const std::map<std::string, OperationDef>& all() const { return defs_; }

  // All operations shipped with the engine.
  static const OperationRegistry& builtin();

 private:
  std::map<std::string, OperationDef> defs_;
};

}  // namespace lightspot
