#pragma once

namespace sota {

// Snapshot reads are permitted only after a completed generation boundary.
// Nested native updates keep reads unavailable until the outer update finishes.
class TerrainSnapshotAvailability {
 public:
  class Update {
   public:
    explicit Update(TerrainSnapshotAvailability& availability) : _availability(&availability) {
      if (_availability->_active_updates++ == 0) {
        _availability->_failed = false;
      }
    }

    Update(const Update&) = delete;
    Update& operator=(const Update&) = delete;

    ~Update() {
      if (_availability) {
        _availability->_failed = true;
        finish();
      }
    }

    // A positive completed stage publishes newly generated data. An ordinary
    // update preserves the previous stage, including the ungenerated state.
    void complete(int completed_stage = 0) {
      if (completed_stage > 0) {
        _availability->_completed_stage = completed_stage;
      }
      finish();
    }

   private:
    void finish() {
      if (_availability->_failed) {
        _availability->_completed_stage = 0;
      }
      --_availability->_active_updates;
      _availability = nullptr;
    }

    TerrainSnapshotAvailability* _availability;
  };

  [[nodiscard]] Update begin_update() { return Update(*this); }

  bool available_through(int stage = 1) const { return stage > 0 && _active_updates == 0 && _completed_stage >= stage; }

 private:
  int _completed_stage = 0;
  int _active_updates = 0;
  bool _failed = false;
};

}  // namespace sota
