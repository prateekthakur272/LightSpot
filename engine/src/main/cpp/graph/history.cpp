#include "graph/history.h"

namespace lightspot {

EditHistory::EditHistory(EditDocument initial, size_t maxEntries)
    : maxEntries_(maxEntries < 2 ? 2 : maxEntries) {
  states_.push_back({std::move(initial), {}});
}

void EditHistory::commit(EditDocument doc, const std::string& key) {
  states_.resize(index_ + 1);  // drop redo branch
  if (lastWasCommit_ && !key.empty() && index_ > 0 && states_[index_].key == key) {
    states_[index_].doc = std::move(doc);
    return;
  }
  states_.push_back({std::move(doc), key});
  ++index_;
  lastWasCommit_ = true;
  if (states_.size() > maxEntries_) {
    states_.erase(states_.begin());
    --index_;
  }
}

bool EditHistory::undo() {
  if (!canUndo()) return false;
  --index_;
  lastWasCommit_ = false;
  return true;
}

bool EditHistory::redo() {
  if (!canRedo()) return false;
  ++index_;
  lastWasCommit_ = false;
  return true;
}

}  // namespace lightspot
