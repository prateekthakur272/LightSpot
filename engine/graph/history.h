// Undo/redo over immutable EditDocument snapshots. Documents are small
// (parameters only), so snapshots are cheap; no pixel data is ever copied.
#pragma once

#include <string>
#include <vector>

#include "graph/edit_document.h"

namespace lightspot {

class EditHistory {
 public:
  explicit EditHistory(EditDocument initial, size_t maxEntries = 200);

  const EditDocument& current() const { return states_[index_].doc; }

  // Records a new state and drops any redo branch. Consecutive commits with the
  // same non-empty coalesceKey (e.g. "exposure-1" during a slider drag) are
  // merged into a single undo step.
  void commit(EditDocument doc, const std::string& coalesceKey = {});

  bool canUndo() const { return index_ > 0; }
  bool canRedo() const { return index_ + 1 < states_.size(); }
  bool undo();
  bool redo();
  size_t size() const { return states_.size(); }

 private:
  struct State { EditDocument doc; std::string key; };
  std::vector<State> states_;
  size_t index_ = 0;
  size_t maxEntries_;
  bool lastWasCommit_ = false;  // coalescing only applies directly after a commit
};

}  // namespace lightspot
