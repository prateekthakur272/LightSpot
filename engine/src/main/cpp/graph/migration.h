// Upgrading saved edit documents to the current operation versions.
//
// An edit is stored as data and must keep meaning the same thing after the engine is updated. Each operation has a `version`; when
// an operation's output or parameters change in a way users would notice, its version is raised and OperationDef::migrate maps the
// old parameters onto the new ones (or documents are knowingly allowed to change). The renderer applies the migration on the fly,
// so old documents always render; migrateDocument() rewrites the stored document so it does not have to be migrated again.
#pragma once

#include <string>
#include <vector>

#include "graph/edit_document.h"
#include "graph/registry.h"

namespace lightspot {

struct MigrationReport {
  bool changed = false;
  std::vector<std::string> notes;   // human readable: "exposure-1: version 1 -> 2"
};

Result<EditDocument> migrateDocument(const EditDocument& doc, MigrationReport* report = nullptr,
                                     const OperationRegistry& registry = OperationRegistry::builtin());

}  // namespace lightspot
