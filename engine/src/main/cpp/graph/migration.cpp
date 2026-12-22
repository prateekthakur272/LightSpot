#include "graph/migration.h"

namespace lightspot {

Result<EditDocument> migrateDocument(const EditDocument& doc, MigrationReport* report, const OperationRegistry& registry) {
  EditDocument out = doc;
  MigrationReport local;
  MigrationReport& rep = report ? *report : local;
  for (Operation& op : out.operations) {
    const OperationDef* def = registry.find(op.type);
    if (!def) continue;   // unknown operations survive untouched (a newer engine may know them)
    if (op.version > def->version) {
      rep.notes.push_back(op.id + ": written by a newer engine (version " + std::to_string(op.version) + " > " + std::to_string(def->version) + "); left as is");
      continue;
    }
    if (op.version == def->version) continue;
    if (def->migrate) {
      op.params = def->migrate(op.params, op.version);
      if (!op.params.isObject()) return makeError(ErrorCode::Internal, "migration of '" + op.type + "' produced a non-object");
    }
    rep.notes.push_back(op.id + ": version " + std::to_string(op.version) + " -> " + std::to_string(def->version));
    op.version = def->version;
    rep.changed = true;
  }
  return out;
}

}  // namespace lightspot
