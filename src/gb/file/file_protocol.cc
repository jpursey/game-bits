// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/file/file_protocol.h"

#include "absl/log/log.h"
#include "gb/container/queue.h"
#include "gb/file/path.h"
#include "gb/file/raw_file.h"

namespace gb {

namespace {

// Paths passed to a protocol must be absolute and normalized, which every
// public function checks before passing them on.
bool IsValidPath(std::string_view path) {
  return IsPathAbsolute(path, PathFlag::kAllowHost) &&
         NormalizePath(path, PathFlag::kAllowHost) == path;
}

}  // namespace

std::vector<std::string> FileProtocol::GetDefaultNames() const { return {}; }

std::string FileProtocol::GetCanonicalPath(std::string_view protocol_name,
                                           std::string_view path) const {
  return std::string(path);
}

std::string FileProtocol::GetForwardedPath(std::string_view protocol_name,
                                           std::string_view path) const {
  return {};
}

FileAttributes FileProtocol::GetAttributeFlags() const { return {}; }

void FileProtocol::Lock(LockType type) {}
void FileProtocol::Unlock(LockType type) {}

PathInfo FileProtocol::GetPathInfo(std::string_view protocol_name,
                                   std::string_view path) {
  if (!IsValidPath(path)) {
    return {};
  }
  Lock(LockType::kQuery);
  auto result = DoGetPathInfo(protocol_name, path);
  Unlock(LockType::kQuery);
  return result;
}

bool FileProtocol::SetAttributes(std::string_view protocol_name,
                                 std::string_view path,
                                 FileAttributes attributes,
                                 FileAttributes mask) {
  if (!IsValidPath(path)) {
    return false;
  }
  Lock(LockType::kModify);
  auto result = DoSetAttributes(protocol_name, path, attributes, mask);
  Unlock(LockType::kModify);
  return result;
}

std::vector<std::string> FileProtocol::List(std::string_view protocol_name,
                                            std::string_view path,
                                            std::string_view pattern,
                                            FolderMode mode, PathTypes types) {
  if (!IsValidPath(path)) {
    return {};
  }
  Lock(LockType::kQuery);
  auto result = DoList(protocol_name, path, pattern, mode, types);
  Unlock(LockType::kQuery);
  return result;
}

bool FileProtocol::CreateFolder(std::string_view protocol_name,
                                std::string_view path, FolderMode mode) {
  if (!IsValidPath(path)) {
    return false;
  }
  Lock(LockType::kModify);
  auto result = DoCreateFolder(protocol_name, path, mode);
  Unlock(LockType::kModify);
  return result;
}

bool FileProtocol::CopyFolder(std::string_view from_protocol_name,
                              std::string_view from_path,
                              std::string_view to_protocol_name,
                              std::string_view to_path) {
  if (!IsValidPath(from_path) || !IsValidPath(to_path)) {
    return false;
  }
  Lock(LockType::kModify);
  auto result =
      DoCopyFolder(from_protocol_name, from_path, to_protocol_name, to_path);
  Unlock(LockType::kModify);
  return result;
}

bool FileProtocol::DeleteFolder(std::string_view protocol_name,
                                std::string_view path, FolderMode mode) {
  if (!IsValidPath(path)) {
    return false;
  }
  Lock(LockType::kModify);
  auto result = DoDeleteFolder(protocol_name, path, mode);
  Unlock(LockType::kModify);
  return result;
}

bool FileProtocol::CopyFile(std::string_view from_protocol_name,
                            std::string_view from_path,
                            std::string_view to_protocol_name,
                            std::string_view to_path) {
  if (!IsValidPath(from_path) || !IsValidPath(to_path)) {
    return false;
  }
  Lock(LockType::kModify);
  auto result =
      DoCopyFile(from_protocol_name, from_path, to_protocol_name, to_path);
  Unlock(LockType::kModify);
  return result;
}

bool FileProtocol::DeleteFile(std::string_view protocol_name,
                              std::string_view path) {
  if (!IsValidPath(path)) {
    return false;
  }
  Lock(LockType::kModify);
  auto result = DoDeleteFile(protocol_name, path);
  Unlock(LockType::kModify);
  return result;
}

bool FileProtocol::MoveFolder(std::string_view from_protocol_name,
                              std::string_view from_path,
                              std::string_view to_protocol_name,
                              std::string_view to_path) {
  if (!IsValidPath(from_path) || !IsValidPath(to_path)) {
    return false;
  }
  Lock(LockType::kModify);
  auto result =
      DoMoveFolder(from_protocol_name, from_path, to_protocol_name, to_path);
  Unlock(LockType::kModify);
  return result;
}

bool FileProtocol::MoveFile(std::string_view from_protocol_name,
                            std::string_view from_path,
                            std::string_view to_protocol_name,
                            std::string_view to_path) {
  if (!IsValidPath(from_path) || !IsValidPath(to_path)) {
    return false;
  }
  Lock(LockType::kModify);
  auto result =
      DoMoveFile(from_protocol_name, from_path, to_protocol_name, to_path);
  Unlock(LockType::kModify);
  return result;
}

std::unique_ptr<RawFile> FileProtocol::OpenFile(std::string_view protocol_name,
                                                std::string_view path,
                                                FileFlags flags) {
  if (!IsValidPath(path)) {
    return nullptr;
  }
  LockType lock_type = LockType::kOpenRead;
  if (flags.IsSet(FileFlag::kCreate)) {
    lock_type = LockType::kModify;
  } else if (flags.IsSet(FileFlag::kWrite)) {
    lock_type = LockType::kOpenWrite;
  }
  Lock(lock_type);
  auto result = DoOpenFile(protocol_name, path, flags);
  Unlock(lock_type);
  return result;
}

std::string FileProtocol::GetCurrentPath(std::string_view protocol_name) {
  Lock(LockType::kQuery);
  auto result = DoGetCurrentPath(protocol_name);
  Unlock(LockType::kQuery);
  return result;
}

bool FileProtocol::SetCurrentPath(std::string_view protocol_name,
                                  std::string_view path) {
  if (!IsValidPath(path)) {
    return false;
  }
  Lock(LockType::kModify);
  auto result = DoSetCurrentPath(protocol_name, path);
  Unlock(LockType::kModify);
  return result;
}

PathInfo FileProtocol::DoGetPathInfo(std::string_view protocol_name,
                                     std::string_view path) {
  LOG(ERROR) << "FileProtocol::DoGetPathInfo not implemented.";
  return {};
}

bool FileProtocol::DoSetAttributes(std::string_view protocol_name,
                                   std::string_view path,
                                   FileAttributes attributes,
                                   FileAttributes mask) {
  const PathInfo info = DoGetPathInfo(protocol_name, path);
  if (info.type == PathType::kInvalid) {
    return false;
  }
  const FileAttributes new_attributes = info.attributes - mask + attributes;
  if (new_attributes == info.attributes) {
    return true;
  }
  if (IsRootPath(path)) {
    return false;
  }
  return BasicSetAttributes(protocol_name, path, new_attributes);
}

std::vector<std::string> FileProtocol::DoList(std::string_view protocol_name,
                                              std::string_view path,
                                              std::string_view pattern,
                                              FolderMode mode,
                                              PathTypes types) {
  if (DoGetPathInfo(protocol_name, path).type != PathType::kFolder) {
    return {};
  }
  std::vector<std::string> result;
  std::vector<std::string> paths = BasicList(protocol_name, path);
  Queue<std::string> remaining(
      std::max<int>(static_cast<int>(paths.size()), 100));
  for (auto& path : paths) {
    remaining.emplace(std::move(path));
  }
  while (!remaining.empty()) {
    std::string current = std::move(remaining.front());
    std::string_view current_path = RemoveProtocol(std::string_view(current));
    remaining.pop();

    const PathInfo current_info =
        DoGetPathInfo(protocol_name, RemoveProtocol(current_path));
    if (current_info.type == PathType::kFolder &&
        mode == FolderMode::kRecursive) {
      paths = BasicList(protocol_name, current_path);
      for (auto& path : paths) {
        remaining.emplace(std::move(path));
      }
    }

    if (types != kAllPathTypes && !types.IsSet(current_info.type)) {
      continue;
    }
    if (!pattern.empty() &&
        !PathMatchesPattern(RemoveFolder(current_path), pattern)) {
      continue;
    }

    result.emplace_back(std::move(current));
  }
  return result;
}

bool FileProtocol::DoCreateFolder(std::string_view protocol_name,
                                  std::string_view path, FolderMode mode) {
  PathInfo info = DoGetPathInfo(protocol_name, path);
  if (info.type != PathType::kInvalid) {
    return info.type == PathType::kFolder;
  }

  if (mode == FolderMode::kNormal) {
    info = DoGetPathInfo(protocol_name, RemoveFilename(path));
    if (info.type != PathType::kFolder) {
      return false;
    }
    return BasicCreateFolder(protocol_name, path);
  }

  std::vector<std::string_view> paths;
  do {
    paths.emplace_back(path);
    const std::string_view parent = RemoveFilename(path);
    if (parent == path) {
      // The root (or a host) doesn't exist, so there is nothing to create the
      // folders in.
      return false;
    }
    path = parent;
    info = DoGetPathInfo(protocol_name, path);
  } while (info.type == PathType::kInvalid);
  if (info.type != PathType::kFolder) {
    return false;
  }
  for (auto it = paths.crbegin(); it != paths.crend(); ++it) {
    if (!BasicCreateFolder(protocol_name, *it)) {
      return false;
    }
  }
  return true;
}

bool FileProtocol::DoDeleteFolder(std::string_view protocol_name,
                                  std::string_view path, FolderMode mode) {
  auto info = DoGetPathInfo(protocol_name, path);
  if (info.type != PathType::kFolder) {
    return info.type == PathType::kInvalid;
  }
  if (IsRootPath(path)) {
    return false;
  }

  auto subfolders =
      DoList(protocol_name, path, {}, FolderMode::kNormal, PathType::kFolder);
  auto files =
      DoList(protocol_name, path, {}, FolderMode::kNormal, PathType::kFile);
  if (mode == FolderMode::kNormal && (!subfolders.empty() || !files.empty())) {
    return false;
  }

  for (const auto& subfolder : subfolders) {
    if (!DoDeleteFolder(protocol_name, RemoveProtocol(subfolder), mode)) {
      return false;
    }
  }
  for (const auto& file : files) {
    if (!DoDeleteFile(protocol_name, RemoveProtocol(file))) {
      return false;
    }
  }

  return BasicDeleteFolder(protocol_name, path);
}

bool FileProtocol::DoCopyFolder(std::string_view from_protocol_name,
                                std::string_view from_path,
                                std::string_view to_protocol_name,
                                std::string_view to_path) {
  auto to_info = DoGetPathInfo(to_protocol_name, to_path);
  if (to_info.type != PathType::kInvalid && to_info.type != PathType::kFolder) {
    return false;
  }
  auto from_info = DoGetPathInfo(from_protocol_name, from_path);
  if (from_info.type != PathType::kFolder) {
    return false;
  }

  auto from_files = DoList(from_protocol_name, from_path, {},
                           FolderMode::kNormal, PathType::kFile);
  auto from_folders = DoList(from_protocol_name, from_path, {},
                             FolderMode::kNormal, PathType::kFolder);

  if (to_info.type == PathType::kInvalid) {
    if (!DoCreateFolder(to_protocol_name, to_path, FolderMode::kNormal)) {
      return false;
    }
  }

  for (const auto& from_file : from_files) {
    from_path = RemoveProtocol(std::string_view{from_file});
    std::string to_file = JoinPath(to_path, RemoveFolder(from_path));
    if (!DoCopyFile(from_protocol_name, from_path, to_protocol_name, to_file)) {
      return false;
    }
  }
  for (const auto& from_folder : from_folders) {
    from_path = RemoveProtocol(std::string_view{from_folder});
    std::string to_folder = JoinPath(to_path, RemoveFolder(from_path));
    if (!DoCopyFolder(from_protocol_name, from_path, to_protocol_name,
                      to_folder)) {
      return false;
    }
  }

  // The attributes are set last, as a read-only folder may stop the copy into
  // it.
  if (to_info.type == PathType::kInvalid && !from_info.attributes.IsEmpty()) {
    return DoSetAttributes(to_protocol_name, to_path, from_info.attributes,
                           GetAttributeFlags());
  }
  return true;
}

bool FileProtocol::DoCopyFile(std::string_view from_protocol_name,
                              std::string_view from_path,
                              std::string_view to_protocol_name,
                              std::string_view to_path) {
  const PathInfo from_info = DoGetPathInfo(from_protocol_name, from_path);
  if (from_info.type != PathType::kFile) {
    return false;
  }
  auto to_info = DoGetPathInfo(to_protocol_name, to_path);
  if (to_info.type == PathType::kFolder) {
    return false;
  } else if (to_info.type == PathType::kInvalid &&
             DoGetPathInfo(to_protocol_name, RemoveFilename(to_path)).type !=
                 PathType::kFolder) {
    return false;
  } else if (GetCanonicalPath(from_protocol_name, from_path) ==
             GetCanonicalPath(to_protocol_name, to_path)) {
    return true;
  }
  if (!BasicCopyFile(from_protocol_name, from_path, to_protocol_name,
                     to_path)) {
    return false;
  }

  // A file that was replaced may keep its own attributes, and a new one may
  // not get the source's. With none on either side, the copy has none.
  if (from_info.attributes.IsEmpty() && to_info.attributes.IsEmpty()) {
    return true;
  }
  return DoSetAttributes(to_protocol_name, to_path, from_info.attributes,
                         GetAttributeFlags());
}

bool FileProtocol::DoDeleteFile(std::string_view protocol_name,
                                std::string_view path) {
  auto info = DoGetPathInfo(protocol_name, path);
  if (info.type != PathType::kFile) {
    return info.type == PathType::kInvalid;
  }
  return BasicDeleteFile(protocol_name, path);
}

bool FileProtocol::DoMoveFolder(std::string_view from_protocol_name,
                                std::string_view from_path,
                                std::string_view to_protocol_name,
                                std::string_view to_path) {
  if (IsRootPath(from_path)) {
    return false;
  }
  return MovePath(from_protocol_name, from_path, to_protocol_name, to_path,
                  PathType::kFolder);
}

bool FileProtocol::DoMoveFile(std::string_view from_protocol_name,
                              std::string_view from_path,
                              std::string_view to_protocol_name,
                              std::string_view to_path) {
  return MovePath(from_protocol_name, from_path, to_protocol_name, to_path,
                  PathType::kFile);
}

bool FileProtocol::MovePath(std::string_view from_protocol_name,
                            std::string_view from_path,
                            std::string_view to_protocol_name,
                            std::string_view to_path, PathType type) {
  if (DoGetPathInfo(from_protocol_name, from_path).type != type) {
    return false;
  }

  // A path that names the same entry in another way (under another name, or in
  // another case where the protocol ignores it) moves to change its name.
  if (GetCanonicalPath(from_protocol_name, from_path) !=
      GetCanonicalPath(to_protocol_name, to_path)) {
    if (DoGetPathInfo(to_protocol_name, to_path).type != PathType::kInvalid ||
        DoGetPathInfo(to_protocol_name, RemoveFilename(to_path)).type !=
            PathType::kFolder) {
      return false;
    }
  } else if (from_protocol_name == to_protocol_name && from_path == to_path) {
    return true;
  }
  if (type == PathType::kFolder) {
    return BasicMoveFolder(from_protocol_name, from_path, to_protocol_name,
                           to_path);
  }
  return BasicMoveFile(from_protocol_name, from_path, to_protocol_name,
                       to_path);
}

std::unique_ptr<RawFile> FileProtocol::DoOpenFile(
    std::string_view protocol_name, std::string_view path, FileFlags flags) {
  auto info = DoGetPathInfo(protocol_name, path);
  if (info.type == PathType::kFolder) {
    return nullptr;
  } else if (info.type == PathType::kInvalid) {
    if (!flags.IsSet(FileFlag::kCreate)) {
      return nullptr;
    }
    if (DoGetPathInfo(protocol_name, RemoveFilename(path)).type !=
        PathType::kFolder) {
      return nullptr;
    }
  } else if (flags.IsSet(FileFlag::kCreate)) {
    flags -= FileFlag::kCreate;
  }
  return BasicOpenFile(protocol_name, path, flags);
}

std::string FileProtocol::DoGetCurrentPath(std::string_view protocol_name) {
  LOG(ERROR) << "FileProtocol::DoGetCurrentPath not implemented.";
  return {};
}

bool FileProtocol::DoSetCurrentPath(std::string_view protocol_name,
                                    std::string_view path) {
  LOG(ERROR) << "FileProtocol::DoSetCurrentPath not implemented.";
  return false;
}

std::vector<std::string> FileProtocol::BasicList(std::string_view protocol_name,
                                                 std::string_view path) {
  LOG(ERROR) << "FileProtocol::BasicList not implemented.";
  return {};
}

bool FileProtocol::BasicCreateFolder(std::string_view protocol_name,
                                     std::string_view path) {
  LOG(ERROR) << "FileProtocol::BasicCreateFolder not implemented.";
  return false;
}

bool FileProtocol::BasicDeleteFolder(std::string_view protocol_name,
                                     std::string_view path) {
  LOG(ERROR) << "FileProtocol::BasicDeleteFolder not implemented.";
  return false;
}

bool FileProtocol::BasicCopyFile(std::string_view from_protocol_name,
                                 std::string_view from_path,
                                 std::string_view to_protocol_name,
                                 std::string_view to_path) {
  auto from_file = DoOpenFile(from_protocol_name, from_path, FileFlag::kRead);
  if (from_file == nullptr) {
    return false;
  }
  auto to_file =
      DoOpenFile(to_protocol_name, to_path,
                 {FileFlag::kCreate, FileFlag::kReset, FileFlag::kWrite});
  if (to_file == nullptr) {
    return false;
  }
  return CopyRawFile(from_file.get(), to_file.get());
}

bool FileProtocol::BasicDeleteFile(std::string_view protocol_name,
                                   std::string_view path) {
  LOG(ERROR) << "FileProtocol::BasicDeleteFile not implemented.";
  return false;
}

bool FileProtocol::BasicMoveFolder(std::string_view from_protocol_name,
                                   std::string_view from_path,
                                   std::string_view to_protocol_name,
                                   std::string_view to_path) {
  LOG(ERROR) << "FileProtocol::BasicMoveFolder not implemented.";
  return false;
}

bool FileProtocol::BasicMoveFile(std::string_view from_protocol_name,
                                 std::string_view from_path,
                                 std::string_view to_protocol_name,
                                 std::string_view to_path) {
  LOG(ERROR) << "FileProtocol::BasicMoveFile not implemented.";
  return false;
}

std::unique_ptr<RawFile> FileProtocol::BasicOpenFile(
    std::string_view protocol_name, std::string_view path, FileFlags flags) {
  LOG(ERROR) << "FileProtocol::BasicOpenFile not implemented.";
  return nullptr;
}

bool FileProtocol::BasicSetAttributes(std::string_view protocol_name,
                                      std::string_view path,
                                      FileAttributes attributes) {
  LOG(ERROR) << "FileProtocol::BasicSetAttributes not implemented.";
  return false;
}

}  // namespace gb
