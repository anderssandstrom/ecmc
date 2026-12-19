#ifndef ECMC_EXCITATION_OWNERSHIP_H
#define ECMC_EXCITATION_OWNERSHIP_H

// Controller-wide selection and ownership. All calls must be serialized
// by the existing controller lifecycle/RT synchronization mechanism.
// No allocation, locks, axis pointers or hardware access in this class.
class ecmcExcitationOwnership {
 public:
  int selectedAxis() const { return selected_; }
  int ownerAxis() const { return owner_; }
  bool active() const { return owner_ >= 0; }

  // Caller validates that the requested axis exists and permits excitation.
  bool select(int axis) {
    if (active() || axis < 0) return false;
    selected_ = axis;
    return true;
  }

  bool acquire() {
    if (active() || selected_ < 0) return false;
    owner_ = selected_;
    return true;
  }

  // Caller must confirm that auto-enable, excitation and controlled
  // stopping are all finished before releasing the owner.
  bool release(int axis, bool motionFinished) {
    if (!active() || owner_ != axis || !motionFinished) return false;
    owner_ = -1;
    return true;
  }

  // Only allowed when no axis is owned.
  bool clearSelection() {
    if (active()) return false;
    selected_ = -1;
    return true;
  }

 private:
  int selected_ = -1;
  int owner_ = -1;
};

#endif
