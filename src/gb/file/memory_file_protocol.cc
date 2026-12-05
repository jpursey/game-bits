// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/file/memory_file_protocol.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <vector>

#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/time/time.h"
#include "gb/base/weak_ptr.h"
#include "gb/file/raw_file.h"

namespace gb {

struct MemoryFileProtocol::Node final : WeakScope<MemoryFileProtocol::Node> {
  Node(PathType type) : WeakScope<Node>(this), type(type) {}
  ~Node() { InvalidateWeakPtrs(); }

  absl::Time GetModifiedTime() const {
    return absl::FromUnixNanos(modified_time_ns);
  }
  void SetModifiedTime(absl::Time time) {
    modified_time_ns = absl::ToUnixNanos(time);
  }

  const PathType type;
  std::atomic<int> open_count = 0;
  std::atomic<int64_t> size = 0;
  std::atomic<int64_t> modified_time_ns = 0;

  // Every open file of the node reads and writes its contents.
  absl::Mutex mutex;
  std::vector<uint8_t> contents ABSL_GUARDED_BY(mutex);

  // Read and written only under the protocol's lock.
  FileAttributes attributes;
};

class MemoryFileProtocol::MemoryFile : public RawFile {
 public:
  // `clock` must outlive the node.
  MemoryFile(Node* node, Clock* clock);
  ~MemoryFile() override;

  // Public overrides for RawFile.
  int64_t SeekEnd() override;
  int64_t SeekTo(int64_t position) override;
  int64_t Write(const void* buffer, int64_t size) override;
  bool Flush() override;
  int64_t Read(void* buffer, int64_t size) override;

 private:
  WeakPtr<Node> node_;
  Clock* const clock_;
  int64_t position_ = 0;
};

MemoryFileProtocol::MemoryFile::MemoryFile(Node* node, Clock* clock)
    : node_(node), clock_(clock) {
  ++node->open_count;
}

MemoryFileProtocol::MemoryFile::~MemoryFile() {
  WeakLock<Node> lock(&node_);
  Node* node = lock.Get();
  if (node != nullptr) {
    --node->open_count;
  }
}

int64_t MemoryFileProtocol::MemoryFile::SeekEnd() {
  WeakLock<Node> lock(&node_);
  Node* node = lock.Get();
  if (node == nullptr) {
    position_ = -1;
  } else {
    absl::MutexLock node_lock(&node->mutex);
    position_ = static_cast<int64_t>(node->contents.size());
  }
  return position_;
}

int64_t MemoryFileProtocol::MemoryFile::SeekTo(int64_t position) {
  WeakLock<Node> lock(&node_);
  Node* node = lock.Get();
  if (node == nullptr) {
    position_ = -1;
  } else {
    absl::MutexLock node_lock(&node->mutex);
    position_ = std::clamp(position, int64_t{0},
                           static_cast<int64_t>(node->contents.size()));
  }
  return position_;
}

int64_t MemoryFileProtocol::MemoryFile::Write(const void* buffer,
                                              int64_t size) {
  WeakLock<Node> lock(&node_);
  Node* node = lock.Get();
  if (node == nullptr) {
    position_ = -1;
    return 0;
  }

  // An empty write changes nothing, even where another open file emptied the
  // node and left this one's position past the end.
  if (size <= 0) {
    return 0;
  }
  absl::MutexLock node_lock(&node->mutex);
  if (position_ + size > static_cast<int64_t>(node->contents.size())) {
    node->contents.resize(position_ + size);
    node->size = position_ + size;
  }
  std::memcpy(node->contents.data() + position_, buffer, size);
  node->SetModifiedTime(clock_->Now());
  position_ += size;
  return size;
}

// Writes go straight to the node, so this only checks that it still exists.
bool MemoryFileProtocol::MemoryFile::Flush() {
  WeakLock<Node> lock(&node_);
  if (lock.Get() == nullptr) {
    position_ = -1;
    return false;
  }
  return true;
}

int64_t MemoryFileProtocol::MemoryFile::Read(void* buffer, int64_t size) {
  WeakLock<Node> lock(&node_);
  Node* node = lock.Get();
  if (node == nullptr) {
    position_ = -1;
    return -1;
  }
  absl::MutexLock node_lock(&node->mutex);

  // Another open file may have emptied the node, leaving this one's position
  // past the end.
  size =
      std::min(size, static_cast<int64_t>(node->contents.size()) - position_);
  if (size <= 0) {
    return 0;
  }
  std::memcpy(buffer, node->contents.data() + position_, size);
  position_ += size;
  return size;
}

MemoryFileProtocol::MemoryFileProtocol(FileProtocolFlags flags,
                                       ReadOnlyFlags read_only_flags,
                                       Clock* clock)
    : flags_(flags), read_only_flags_(read_only_flags), clock_(clock) {
  nodes_["/"] = std::make_unique<Node>(PathType::kFolder);
}

MemoryFileProtocol::~MemoryFileProtocol() {}

FileProtocolFlags MemoryFileProtocol::GetFlags() const { return flags_; }

FileAttributes MemoryFileProtocol::GetAttributeFlags() const {
  return {FileAttribute::kReadOnly, FileAttribute::kHidden};
}

std::vector<std::string> MemoryFileProtocol::GetDefaultNames() const {
  return {"mem"};
}

void MemoryFileProtocol::Lock(LockType type) ABSL_NO_THREAD_SAFETY_ANALYSIS {
  if (type == LockType::kQuery) {
    mutex_.ReaderLock();
  } else {
    mutex_.WriterLock();
  }
}

void MemoryFileProtocol::Unlock(LockType type) ABSL_NO_THREAD_SAFETY_ANALYSIS {
  if (type == LockType::kQuery) {
    mutex_.ReaderUnlock();
  } else {
    mutex_.WriterUnlock();
  }
}

PathInfo MemoryFileProtocol::DoGetPathInfo(std::string_view protocol_name,
                                           std::string_view path) {
  auto it = nodes_.find(path);
  if (it == nodes_.end()) {
    return {};
  }
  Node* node = it->second.get();
  if (node->type == PathType::kFolder) {
    return {PathType::kFolder, 0, node->attributes};
  }
  return {PathType::kFile, node->size, node->attributes,
          node->GetModifiedTime()};
}

bool MemoryFileProtocol::BasicSetAttributes(std::string_view protocol_name,
                                            std::string_view path,
                                            FileAttributes attributes) {
  nodes_.find(path)->second->attributes = attributes;
  return true;
}

std::vector<std::string> MemoryFileProtocol::BasicList(
    std::string_view protocol_name, std::string_view path) {
  std::string prefix;
  if (path == "/") {
    prefix = "/";
  } else {
    prefix = absl::StrCat(path, "/");
  }
  std::vector<std::string> paths;
  for (auto it = nodes_.lower_bound(prefix);
       it != nodes_.end() && absl::StartsWith(it->first, prefix); ++it) {
    std::string_view item_path = it->first;
    item_path.remove_prefix(prefix.size());
    if (item_path.empty() ||
        item_path.find_first_of('/') != std::string_view::npos) {
      continue;
    }
    paths.emplace_back(absl::StrCat(protocol_name, ":", prefix, item_path));
  }
  return paths;
}

bool MemoryFileProtocol::BasicCreateFolder(std::string_view protocol_name,
                                           std::string_view path) {
  nodes_[absl::StrCat(path)] = std::make_unique<Node>(PathType::kFolder);
  return true;
}

bool MemoryFileProtocol::BasicDeleteFolder(std::string_view protocol_name,
                                           std::string_view path) {
  nodes_.erase(absl::StrCat(path));
  return true;
}

bool MemoryFileProtocol::BasicDeleteFile(std::string_view protocol_name,
                                         std::string_view path) {
  auto it = nodes_.find(path);
  Node* node = it->second.get();
  if (node->open_count > 0) {
    return false;
  }
  if (read_only_flags_.IsSet(ReadOnlyFlag::kPreventDelete) &&
      node->attributes.IsSet(FileAttribute::kReadOnly)) {
    return false;
  }
  nodes_.erase(it);
  return true;
}

bool MemoryFileProtocol::BasicMoveFolder(std::string_view from_protocol_name,
                                         std::string_view from_path,
                                         std::string_view to_protocol_name,
                                         std::string_view to_path) {
  // Nothing is moved unless everything can be, so the folder's paths are all
  // found before any of them change.
  const std::string prefix = absl::StrCat(from_path, "/");
  std::vector<Nodes::iterator> moved = {nodes_.find(from_path)};
  for (auto it = nodes_.lower_bound(prefix);
       it != nodes_.end() && absl::StartsWith(it->first, prefix); ++it) {
    if (it->second->open_count > 0) {
      return false;
    }
    moved.push_back(it);
  }
  for (const auto& it : moved) {
    auto node = nodes_.extract(it);
    node.key() = absl::StrCat(
        to_path, std::string_view(node.key()).substr(from_path.size()));
    nodes_.insert(std::move(node));
  }
  return true;
}

bool MemoryFileProtocol::BasicMoveFile(std::string_view from_protocol_name,
                                       std::string_view from_path,
                                       std::string_view to_protocol_name,
                                       std::string_view to_path) {
  auto it = nodes_.find(from_path);
  if (it->second->open_count > 0) {
    return false;
  }
  auto node = nodes_.extract(it);
  node.key() = std::string(to_path);
  nodes_.insert(std::move(node));
  return true;
}

std::unique_ptr<RawFile> MemoryFileProtocol::BasicOpenFile(
    std::string_view protocol_name, std::string_view path, FileFlags flags) {
  if (flags.IsSet(FileFlag::kCreate)) {
    auto& new_node = nodes_[absl::StrCat(path)];
    new_node = std::make_unique<Node>(PathType::kFile);
    new_node->SetModifiedTime(clock_->Now());
    return std::make_unique<MemoryFile>(new_node.get(), clock_);
  }

  Node* node = nodes_.find(path)->second.get();
  if (flags.IsSet(FileFlag::kWrite) &&
      node->attributes.IsSet(FileAttribute::kReadOnly)) {
    return nullptr;
  }
  if (flags.IsSet(FileFlag::kReset)) {
    absl::MutexLock node_lock(&node->mutex);
    node->contents.clear();
    node->size = 0;
    node->SetModifiedTime(clock_->Now());
  }
  return std::make_unique<MemoryFile>(node, clock_);
}

}  // namespace gb
