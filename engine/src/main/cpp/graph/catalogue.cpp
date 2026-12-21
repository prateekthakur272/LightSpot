#include "graph/catalogue.h"

#include "graph/looks.h"
#include "graph/registry.h"

namespace lightspot {

std::string looksJson() {
  Json arr = Json::array();
  for (const Preset& p : builtinLooks()) arr.push(p.toJson());
  return arr.dump();
}

std::string operationsJson() {
  Json arr = Json::array();
  for (const auto& [type, def] : OperationRegistry::builtin().all()) {
    Json o = Json::object();
    o.set("type", type).set("version", def.version).set("tileable", def.tileable);
    o.set("imageSpecific", isImageSpecificOp(type)).set("source", def.sourceOp);
    auto defaults = def.normalize(Json::object());
    o.set("defaults", defaults ? defaults.take() : Json::object());
    arr.push(std::move(o));
  }
  return arr.dump();
}

}  // namespace lightspot
