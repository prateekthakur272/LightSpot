#include "graph/edit_document.h"

#include <algorithm>

namespace lightspot {

const Operation* EditDocument::find(const std::string& id) const {
  auto it = std::find_if(operations.begin(), operations.end(), [&](const Operation& o) { return o.id == id; });
  return it == operations.end() ? nullptr : &*it;
}

void EditDocument::upsert(Operation op) {
  auto it = std::find_if(operations.begin(), operations.end(), [&](const Operation& o) { return o.id == op.id; });
  if (it == operations.end()) operations.push_back(std::move(op));
  else *it = std::move(op);
}

bool EditDocument::remove(const std::string& id) {
  auto it = std::remove_if(operations.begin(), operations.end(), [&](const Operation& o) { return o.id == id; });
  const bool removed = it != operations.end();
  operations.erase(it, operations.end());
  return removed;
}

Json EditDocument::toJson() const {
  Json src = Json::object();
  src.set("assetId", source.assetId).set("uri", source.uri);
  if (!source.contentHash.empty()) src.set("contentHash", source.contentHash);

  Json ops = Json::array();
  for (const Operation& o : operations) {
    Json j = Json::object();
    j.set("id", o.id).set("type", o.type).set("version", o.version).set("enabled", o.enabled);
    j.set("parameters", o.params.isObject() ? o.params : Json::object());
    ops.push(std::move(j));
  }
  Json root = Json::object();
  root.set("schemaVersion", schemaVersion).set("source", std::move(src)).set("operations", std::move(ops));
  return root;
}

Result<EditDocument> EditDocument::fromJson(const Json& j) {
  if (!j.isObject()) return makeError(ErrorCode::ParseError, "edit document must be an object");
  EditDocument doc;
  doc.schemaVersion = static_cast<int>(j["schemaVersion"].number(0));
  if (doc.schemaVersion < 1) return makeError(ErrorCode::ParseError, "missing or invalid schemaVersion");
  if (doc.schemaVersion > kEditSchemaVersion)
    return makeError(ErrorCode::UnsupportedFormat,
                     "edit document schema " + std::to_string(doc.schemaVersion) + " is newer than supported");

  const Json& s = j["source"];
  doc.source.assetId = s["assetId"].string();
  doc.source.uri = s["uri"].string();
  doc.source.contentHash = s["contentHash"].string();

  for (const Json& o : j["operations"].items()) {
    if (!o.isObject() || !o["type"].isString() || o["type"].string().empty())
      return makeError(ErrorCode::ParseError, "operation without a type");
    Operation op;
    op.type = o["type"].string();
    op.id = o["id"].isString() ? o["id"].string() : op.type + "-" + std::to_string(doc.operations.size() + 1);
    op.version = static_cast<int>(o["version"].number(1));
    op.enabled = o["enabled"].isBool() ? o["enabled"].boolean() : true;
    if (!o["parameters"].isNull() && !o["parameters"].isObject())
      return makeError(ErrorCode::ParseError, "operation '" + op.id + "': parameters must be an object");
    op.params = o["parameters"].isObject() ? o["parameters"] : Json::object();
    if (doc.find(op.id)) return makeError(ErrorCode::ParseError, "duplicate operation id: " + op.id);
    doc.operations.push_back(std::move(op));
  }
  return doc;
}

Result<EditDocument> EditDocument::parse(std::string_view text) {
  auto j = Json::parse(text);
  if (!j) return j.error();
  return fromJson(j.value());
}

}  // namespace lightspot
