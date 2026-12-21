#include "graph/preset.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

namespace lightspot {

Json Preset::toJson() const {
  Json ops = Json::array();
  for (const Operation& o : operations) {
    Json j = Json::object();
    j.set("type", o.type).set("version", o.version).set("parameters", o.params);
    ops.push(std::move(j));
  }
  Json root = Json::object();
  root.set("name", name).set("schemaVersion", 1).set("operations", std::move(ops));
  if (!brand.empty()) root.set("brand", brand);
  if (!description.empty()) root.set("description", description);
  if (monochrome) root.set("monochrome", true);
  return root;
}

Result<Preset> Preset::fromJson(const Json& j) {
  if (!j.isObject()) return makeError(ErrorCode::ParseError, "preset must be an object");
  Preset p;
  p.name = j["name"].string();
  p.brand = j["brand"].string();
  p.description = j["description"].string();
  p.monochrome = j["monochrome"].boolean(false);
  for (const Json& o : j["operations"].items()) {
    if (!o["type"].isString()) return makeError(ErrorCode::ParseError, "preset operation without a type");
    if (!o["parameters"].isNull() && !o["parameters"].isObject())
      return makeError(ErrorCode::ParseError, "preset parameters must be an object");
    Operation op;
    op.type = o["type"].string();
    op.id = op.type;
    op.version = static_cast<int>(o["version"].number(1));
    op.params = o["parameters"].isObject() ? o["parameters"] : Json::object();
    p.operations.push_back(std::move(op));
  }
  return p;
}

Result<Preset> Preset::parse(std::string_view text) {
  auto j = Json::parse(text);
  if (!j) return j.error();
  return fromJson(j.value());
}

namespace {

// Moves every number in `v` towards the matching one in `def` by (1 - amount).
using HoldFn = const std::function<bool(const std::string&)>*;
using NeutralFn = const std::function<std::optional<double>(const std::string&)>*;

Json scale(const Json& v, const Json& def, double amount, HoldFn holds = nullptr, NeutralFn neutral = nullptr) {
  if (v.isNumber()) return def.isNumber() ? Json(def.number() + (v.number() - def.number()) * amount) : v;
  if (v.isObject()) {
    Json out = Json::object();
    for (const auto& [k, child] : v.members()) {
      const bool hold = k == "seed" || (holds && *holds && (*holds)(k));   // seeds and hue-like directions are not amounts
      Json base = def[k];
      if (!hold && child.isNumber() && neutral && *neutral)
        if (auto n = (*neutral)(k)) base = Json(*n);
      out.set(k, hold ? child : scale(child, base, amount, holds, neutral));
    }
    return out;
  }
  if (v.isArray()) {
    // [x, y] point of a curve: slide y towards the identity line.
    if (v.items().size() == 2 && v.items()[0].isNumber() && v.items()[1].isNumber()) {
      const double x = v.items()[0].number(), y = v.items()[1].number();
      return Json::array().push(x).push(x + (y - x) * amount);
    }
    Json out = Json::array();
    for (const Json& c : v.items()) out.push(scale(c, Json(), amount, holds, neutral));
    return out;
  }
  return v;
}

}  // namespace

Result<EditDocument> applyPreset(const EditDocument& doc, const Preset& preset, float amount,
                                 const OperationRegistry& registry) {
  const double a = std::clamp(static_cast<double>(amount), 0.0, 1.0);
  EditDocument out = doc;
  for (const Operation& po : preset.operations) {
    if (isImageSpecificOp(po.type))
      return makeError(ErrorCode::InvalidArgument, "'" + po.type + "' cannot be part of a preset");
    const OperationDef* def = registry.find(po.type);
    if (!def) return makeError(ErrorCode::InvalidArgument, "preset uses unknown operation '" + po.type + "'");
    auto target = def->normalize(po.params);
    if (!target) return target.error();
    auto neutral = def->normalize(Json::object());
    if (!neutral) return neutral.error();

    Operation merged;
    merged.type = po.type;
    merged.version = def->version;
    merged.enabled = true;
    merged.params = scale(target.value(), neutral.value(), a, &def->presetHolds, &def->presetNeutral);

    auto it = std::find_if(out.operations.begin(), out.operations.end(), [&](const Operation& o) { return o.type == po.type; });
    if (it != out.operations.end()) {
      merged.id = it->id;
      *it = std::move(merged);
    } else {
      int n = 1;
      std::string id;
      do { id = po.type + "-" + std::to_string(n++); } while (out.find(id));
      merged.id = std::move(id);
      out.operations.push_back(std::move(merged));
    }
  }
  return out;
}

}  // namespace lightspot
