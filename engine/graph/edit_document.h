// Non-destructive edit description: source reference + ordered, versioned operations.
// Pixels are never stored here. Unknown operations survive a load/save round
// trip so documents written by newer versions are not corrupted.
#pragma once

#include <string>
#include <vector>

#include "base/json.h"

namespace lightspot {

constexpr int kEditSchemaVersion = 1;

struct Operation {
  std::string id;       // stable identifier within the document, e.g. "exposure-1"
  std::string type;     // registry key, e.g. "exposure"
  int version = 1;      // per-operation parameter schema version
  Json params = Json::object();
  bool enabled = true;
};

struct SourceRef {
  std::string assetId;
  std::string uri;
  std::string contentHash;  // optional fingerprint to detect a changed/moved source
};

struct EditDocument {
  int schemaVersion = kEditSchemaVersion;
  SourceRef source;
  std::vector<Operation> operations;  // applied in order

  const Operation* find(const std::string& id) const;
  // Replaces the operation with the same id, or appends it.
  void upsert(Operation op);
  bool remove(const std::string& id);

  Json toJson() const;
  std::string serialize(int indent = 2) const { return toJson().dump(indent); }
  static Result<EditDocument> fromJson(const Json& j);
  static Result<EditDocument> parse(std::string_view text);
};

}  // namespace lightspot
