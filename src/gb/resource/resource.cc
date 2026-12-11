// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/resource/resource.h"

#include <utility>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "gb/resource/resource_system.h"

namespace gb {

Resource::Resource(ResourceEntry entry, ResourceFlags flags)
    : entry_(std::move(entry)), flags_(flags) {
  entry_.GetSystem()->AddResource({}, this);
}

Resource::~Resource() {
  LOG_IF(ERROR, ref_count_ != 0)
      << "Resource " << entry_.GetType()->GetTypeName() << "(" << entry_.GetId()
      << ") is getting deleted with " << ref_count_
      << " references (including manager reference)";
  // ResourceEntry destructor will remove the resource from the system.
}

void Resource::SetResourceVisible(bool visible) {
  absl::MutexLock lock(mutex_);
  if (visible && state_ == State::kNew) {
    state_ = State::kActive;
  }
  visible_ = visible;
}

bool Resource::MaybeDelete(ResourceInternal) {
  // We have to lock the ResourceSystem while we attempt to delete the Resource,
  // in order to synchronize with any resource lookups that could be happening
  // at the same time.
  entry_.GetSystem()->ResourceLock({});
  mutex_.lock();
  const bool in_release =
      (flags_.IsSet(ResourceFlag::kAutoRelease) && state_ == State::kReleasing);
  int expected = (in_release ? 2 : 1);
  bool can_delete = ref_count_.compare_exchange_strong(expected, 0);
  if (can_delete) {
    state_ = State::kDeleting;
  }
  mutex_.unlock();
  entry_.GetSystem()->ResourceUnlock({});

  // If we are in a release method, we need to defer the deletion until this
  // Resource is no longer in the callstack.
  if (can_delete && !in_release) {
    delete this;
  }
  return can_delete;
}

void Resource::DoAutoVisible() {
  ++ref_count_;

  absl::MutexLock lock(mutex_);
  if (state_ == State::kNew) {
    state_ = State::kActive;
    visible_ = true;
  }
}

void Resource::Release() {
  mutex_.lock();
  state_ = State::kReleasing;

  // Trigger any registered release behavior.
  mutex_.unlock();
  entry_.GetSystem()->ReleaseResource({}, this);
  mutex_.lock();

  // If the reference count is zero, then MaybeDelete was successfully called
  // inside the release callback, so we need to delete ourselves.
  if (state_ == State::kDeleting) {
    mutex_.unlock();
    delete this;
    return;
  }

  --ref_count_;
  state_ = State::kActive;
  mutex_.unlock();
}

void Resource::Delete() {
  mutex_.lock();
  CHECK(state_ == State::kNew) << "Resource was visible in resource system "
                                  "and cannot be force deleted.";
  int expected = 1;
  CHECK(ref_count_.compare_exchange_strong(expected, 0))
      << "Resource is referenced already and cannot be force deleted.";
  state_ = State::kDeleting;
  mutex_.unlock();
  delete this;
}

}  // namespace gb
