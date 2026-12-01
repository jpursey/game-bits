// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/file/file_system.h"

#include <algorithm>

#include "absl/log/check.h"
#include "absl/memory/memory.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/strip.h"
#include "gb/file/file_protocol.h"
#include "gb/file/path.h"
#include "gb/file/raw_file.h"

namespace gb {

namespace {

bool ValidateProtocolFlags(FileProtocolFlags flags) {
  if (flags.IsSet(FileProtocolFlag::kList) &&
      !flags.IsSet(FileProtocolFlag::kInfo)) {
    return false;
  }
  if (flags.IsSet(FileProtocolFlag::kFolderCreate) &&
      !flags.IsSet(FileProtocolFlag::kFileCreate)) {
    return false;
  }
  if (flags.IsSet(FileProtocolFlag::kFileCreate) &&
      !flags.IsSet(FileProtocolFlag::kFileWrite)) {
    return false;
  }
  if (flags.IsSet(FileProtocolFlag::kMove) &&
      !flags.IsSet(FileProtocolFlag::kFileCreate)) {
    return false;
  }
  if (!flags.Intersects(
          {FileProtocolFlag::kFileRead, FileProtocolFlag::kFileWrite})) {
    return false;
  }
  return true;
}

}  // namespace

FileSystem::FileSystem() {}
FileSystem::~FileSystem() {}

bool FileSystem::Register(std::unique_ptr<FileProtocol> protocol) {
  if (protocol == nullptr) {
    return false;
  }

  // The names are read before the protocol is moved into the argument, as the
  // order arguments are evaluated in is unspecified.
  std::vector<std::string> protocol_names = protocol->GetDefaultNames();
  return Register(std::move(protocol), std::move(protocol_names));
}

bool FileSystem::Register(std::unique_ptr<FileProtocol> protocol,
                          const std::string& protocol_name) {
  std::vector<std::string> protocol_names = {protocol_name};
  return Register(std::move(protocol), std::move(protocol_names));
}

bool FileSystem::Register(std::unique_ptr<FileProtocol> protocol,
                          std::vector<std::string> protocol_names) {
  if (protocol == nullptr || protocol_names.empty() ||
      !ValidateProtocolFlags(protocol->GetFlags())) {
    return false;
  }
  for (const auto& protocol_name : protocol_names) {
    if (!IsValidProtocolName(protocol_name)) {
      return false;
    }
    if (IsRegistered(protocol_name)) {
      return false;
    }
  }
  for (const auto& protocol_name : protocol_names) {
    protocol_map_[protocol_name] = {.protocol = protocol.get(),
                                    .protocol_name = protocol_name};
  }
  protocols_.push_back({.protocol = std::move(protocol),
                        .canonical_name = std::move(protocol_names.front())});
  return true;
}

bool FileSystem::Register(std::string_view folder_path,
                          std::string_view protocol_name) {
  if (!IsValidProtocolName(protocol_name) || IsRegistered(protocol_name) ||
      !IsValidFolder(folder_path)) {
    return false;
  }
  auto [folder, folder_protocol_name, protocol] =
      GetNormalizedPath(folder_path);
  protocol_map_[protocol_name] = {
      .protocol = protocol,
      .protocol_name = std::move(folder_protocol_name),
      .folder = std::move(folder),
  };
  return true;
}

bool FileSystem::IsRegistered(std::string_view protocol_name) const {
  return protocol_map_.contains(protocol_name);
}

std::vector<std::string> FileSystem::GetProtocolNames() const {
  std::vector<std::string> protocol_names;
  protocol_names.reserve(protocol_map_.size());
  for (const auto& protocol : protocol_map_) {
    protocol_names.emplace_back(protocol.first);
  }
  return protocol_names;
}

bool FileSystem::SetDefaultProtocol(const std::string& protocol_name) {
  if (!IsRegistered(protocol_name)) {
    return false;
  }
  default_protocol_name_ = protocol_name;
  return true;
}

const std::string& FileSystem::GetDefaultProtocolName() const {
  return default_protocol_name_;
}

FileProtocolFlags FileSystem::GetFlags(const std::string& protocol_name) const {
  auto it = protocol_map_.find(protocol_name);
  if (it == protocol_map_.end()) {
    return {};
  }
  const FileProtocolFlags flags = it->second.protocol->GetFlags();
  return it->second.IsFolder() ? flags + FileProtocolFlag::kCurrentPath : flags;
}

FileAttributes FileSystem::GetAttributeFlags(
    std::string_view protocol_name) const {
  auto it = protocol_map_.find(protocol_name);
  if (it == protocol_map_.end()) {
    return {};
  }
  return DoGetAttributeFlags(it->second.protocol);
}

FileAttributes FileSystem::DoGetAttributeFlags(const FileProtocol* protocol) {
  if (!protocol->GetFlags().IsSet(FileProtocolFlag::kInfo)) {
    return {};
  }
  return protocol->GetAttributeFlags();
}

std::string FileSystem::GetCurrentFolder(std::string_view protocol_name) {
  auto it = protocol_map_.find(protocol_name);
  if (it == protocol_map_.end()) {
    return {};
  }
  return DoGetCurrentFolder(it->second);
}

std::string FileSystem::DoGetCurrentFolder(
    const NamedProtocol& named_protocol) {
  if (named_protocol.IsFolder()) {
    absl::MutexLock lock(&current_path_mutex_);
    return named_protocol.current_path;
  }
  if (!named_protocol.protocol->GetFlags().IsSet(
          FileProtocolFlag::kCurrentPath)) {
    return {};
  }
  return named_protocol.protocol->GetCurrentPath(named_protocol.protocol_name);
}

bool FileSystem::SetCurrentFolder(std::string_view path) {
  auto [protocol_name, protocol_path] = SplitProtocol(path);
  auto it = protocol_map_.find(protocol_name);
  if (it == protocol_map_.end()) {
    return false;
  }
  NamedProtocol& named_protocol = it->second;
  std::string current_path = GetAbsolutePath(named_protocol, protocol_path);
  if (current_path.empty()) {
    return false;
  }
  if (named_protocol.IsFolder()) {
    if (!IsValidFolder(path)) {
      return false;
    }
    absl::MutexLock lock(&current_path_mutex_);
    named_protocol.current_path = std::move(current_path);
    return true;
  }
  return named_protocol.protocol->GetFlags().IsSet(
             FileProtocolFlag::kCurrentPath) &&
         named_protocol.protocol->SetCurrentPath(named_protocol.protocol_name,
                                                 current_path);
}

std::vector<std::string> FileSystem::List(std::string_view path,
                                          std::string_view pattern,
                                          FolderMode mode) {
  return DoList(path, pattern, mode, {PathType::kFile, PathType::kFolder});
}

std::vector<std::string> FileSystem::ListFolders(std::string_view path,
                                                 std::string_view pattern,
                                                 FolderMode mode) {
  return DoList(path, pattern, mode, PathType::kFolder);
}

std::vector<std::string> FileSystem::ListFiles(std::string_view path,
                                               std::string_view pattern,
                                               FolderMode mode) {
  return DoList(path, pattern, mode, PathType::kFile);
}

std::vector<std::string> FileSystem::DoList(std::string_view path,
                                            std::string_view pattern,
                                            FolderMode mode, PathTypes types) {
  auto [normalized_path, protocol_name, protocol] = GetNormalizedPath(path);
  if (normalized_path.empty() ||
      !protocol->GetFlags().IsSet(FileProtocolFlag::kList)) {
    return {};
  }
  std::vector<std::string> paths =
      protocol->List(protocol_name, normalized_path, pattern, mode, types);

  // Paths under a name for a folder are listed under that name, without the
  // folder (keeping the / that follows it).
  const std::string listed_protocol_name = SplitProtocol(path).first;
  auto it = protocol_map_.find(listed_protocol_name);
  if (it == protocol_map_.end() || !it->second.IsFolder()) {
    return paths;
  }
  const std::string folder_prefix = absl::StrCat(
      protocol_name, ":", absl::StripSuffix(it->second.folder, "/"));
  for (std::string& listed_path : paths) {
    std::string_view folder_path = listed_path;
    if (absl::ConsumePrefix(&folder_path, folder_prefix)) {
      listed_path = absl::StrCat(listed_protocol_name, ":", folder_path);
    }
  }
  return paths;
}

bool FileSystem::CreateFolder(std::string_view path, FolderMode mode) {
  auto [normalized_path, protocol_name, protocol] = GetNormalizedPath(path);
  if (normalized_path.empty()) {
    return false;
  }
  path = normalized_path;
  if (!protocol->GetFlags().IsSet(FileProtocolFlag::kFolderCreate)) {
    return false;
  }
  return protocol->CreateFolder(protocol_name, path, mode);
}

bool FileSystem::DeleteFolder(std::string_view path, FolderMode mode) {
  auto [normalized_path, protocol_name, protocol] = GetNormalizedPath(path);
  if (normalized_path.empty()) {
    return false;
  }
  path = normalized_path;
  if (!protocol->GetFlags().IsSet(FileProtocolFlag::kFolderCreate)) {
    return false;
  }
  return protocol->DeleteFolder(protocol_name, path, mode);
}

bool FileSystem::DeleteFile(std::string_view path) {
  auto [normalized_path, protocol_name, protocol] = GetNormalizedPath(path);
  if (normalized_path.empty()) {
    return false;
  }
  path = normalized_path;
  if (!protocol->GetFlags().IsSet(FileProtocolFlag::kFileCreate)) {
    return false;
  }
  return protocol->DeleteFile(protocol_name, path);
}

bool FileSystem::CopyFolder(std::string_view from_path,
                            std::string_view to_path) {
  auto [normalized_from_path, from_protocol_name, from_protocol] =
      GetNormalizedPath(from_path);
  auto [normalized_to_path, to_protocol_name, to_protocol] =
      GetNormalizedPath(to_path);
  if (normalized_from_path.empty() || normalized_to_path.empty()) {
    return false;
  }
  from_path = normalized_from_path;
  to_path = normalized_to_path;

  auto from_flags = from_protocol->GetFlags();
  auto to_flags =
      (from_protocol == to_protocol ? from_flags : to_protocol->GetFlags());
  if (!to_flags.IsSet(FileProtocolFlag::kFolderCreate)) {
    return false;
  }

  // A protocol copies between its own names itself, so only a copy between
  // protocols is generic.
  if (from_protocol != to_protocol) {
    if (!from_flags.IsSet(
            {FileProtocolFlag::kFileRead, FileProtocolFlag::kList}) ||
        !to_flags.IsSet({FileProtocolFlag::kFolderCreate,
                         FileProtocolFlag::kFileCreate,
                         FileProtocolFlag::kFileWrite})) {
      return false;
    }
    return GenericCopyFolder(from_protocol_name, from_protocol, from_path,
                             to_protocol_name, to_protocol, to_path);
  }

  // A folder can't be copied into itself, which may be named by another of the
  // protocol's names.
  const std::string canonical_from_path =
      from_protocol->GetCanonicalPath(from_protocol_name, from_path);
  const std::string canonical_to_path =
      from_protocol->GetCanonicalPath(to_protocol_name, to_path);
  if (IsRootPath(canonical_from_path) ||
      canonical_from_path == canonical_to_path ||
      absl::StartsWith(canonical_to_path,
                       absl::StrCat(canonical_from_path, "/"))) {
    return false;
  }
  return from_protocol->CopyFolder(from_protocol_name, from_path,
                                   to_protocol_name, to_path);
}

bool FileSystem::CopyFile(std::string_view from_path,
                          std::string_view to_path) {
  auto [normalized_from_path, from_protocol_name, from_protocol] =
      GetNormalizedPath(from_path);
  auto [normalized_to_path, to_protocol_name, to_protocol] =
      GetNormalizedPath(to_path);
  if (normalized_from_path.empty() || normalized_to_path.empty()) {
    return false;
  }
  from_path = normalized_from_path;
  to_path = normalized_to_path;

  auto from_flags = from_protocol->GetFlags();
  auto to_flags =
      (from_protocol == to_protocol ? from_flags : to_protocol->GetFlags());
  if (!to_flags.IsSet(FileProtocolFlag::kFileCreate)) {
    return false;
  }
  if (from_protocol != to_protocol) {
    if (!from_flags.IsSet(FileProtocolFlag::kFileRead) ||
        !to_flags.IsSet(
            {FileProtocolFlag::kFileCreate, FileProtocolFlag::kFileWrite})) {
      return false;
    }
    return GenericCopyFile(from_protocol_name, from_protocol, from_path,
                           to_protocol_name, to_protocol, to_path);
  }
  return from_protocol->CopyFile(from_protocol_name, from_path,
                                 to_protocol_name, to_path);
}

bool FileSystem::MoveFolder(std::string_view from_path,
                            std::string_view to_path) {
  auto [normalized_from_path, from_protocol_name, from_protocol] =
      GetNormalizedPath(from_path);
  auto [normalized_to_path, to_protocol_name, to_protocol] =
      GetNormalizedPath(to_path);
  if (normalized_from_path.empty() || normalized_to_path.empty() ||
      from_protocol != to_protocol ||
      !from_protocol->GetFlags().IsSet(
          {FileProtocolFlag::kMove, FileProtocolFlag::kFolderCreate})) {
    return false;
  }

  // A folder can't be moved into itself, which may be named by another of the
  // protocol's names.
  const std::string canonical_from_path =
      from_protocol->GetCanonicalPath(from_protocol_name, normalized_from_path);
  const std::string canonical_to_path =
      from_protocol->GetCanonicalPath(to_protocol_name, normalized_to_path);
  if (IsRootPath(canonical_from_path) ||
      absl::StartsWith(canonical_to_path,
                       absl::StrCat(canonical_from_path, "/"))) {
    return false;
  }
  return from_protocol->MoveFolder(from_protocol_name, normalized_from_path,
                                   to_protocol_name, normalized_to_path);
}

bool FileSystem::MoveFile(std::string_view from_path,
                          std::string_view to_path) {
  auto [normalized_from_path, from_protocol_name, from_protocol] =
      GetNormalizedPath(from_path);
  auto [normalized_to_path, to_protocol_name, to_protocol] =
      GetNormalizedPath(to_path);
  if (normalized_from_path.empty() || normalized_to_path.empty() ||
      from_protocol != to_protocol ||
      !from_protocol->GetFlags().IsSet(FileProtocolFlag::kMove)) {
    return false;
  }
  return from_protocol->MoveFile(from_protocol_name, normalized_from_path,
                                 to_protocol_name, normalized_to_path);
}

PathInfo FileSystem::GetPathInfo(std::string_view path) {
  auto [normalized_path, protocol_name, protocol] = GetNormalizedPath(path);
  if (normalized_path.empty()) {
    return {};
  }
  path = normalized_path;
  if (!protocol->GetFlags().IsSet(FileProtocolFlag::kInfo)) {
    return {};
  }
  return protocol->GetPathInfo(protocol_name, path);
}

std::string FileSystem::GetCanonicalPath(std::string_view path) {
  auto [normalized_path, protocol_name, protocol] = GetNormalizedPath(path);
  if (normalized_path.empty()) {
    return {};
  }
  auto it = std::find_if(protocols_.begin(), protocols_.end(),
                         [protocol](const RegisteredProtocol& registered) {
                           return registered.protocol.get() == protocol;
                         });
  CHECK(it != protocols_.end())
      << "Protocol for " << path << " is not registered";
  return absl::StrCat(
      it->canonical_name, ":",
      protocol->GetCanonicalPath(protocol_name, normalized_path));
}

bool FileSystem::SetAttributes(std::string_view path, FileAttributes attributes,
                               FileAttributes mask) {
  auto [normalized_path, protocol_name, protocol] = GetNormalizedPath(path);
  if (normalized_path.empty() ||
      !protocol->GetFlags().IsSet(
          {FileProtocolFlag::kInfo, FileProtocolFlag::kFileWrite})) {
    return false;
  }
  attributes = Intersect(attributes, mask);
  const FileAttributes attribute_flags = protocol->GetAttributeFlags();
  if (!attribute_flags.IsSet(attributes)) {
    return false;
  }
  return protocol->SetAttributes(protocol_name, normalized_path, attributes,
                                 Intersect(mask, attribute_flags));
}

std::unique_ptr<File> FileSystem::OpenFile(std::string_view path,
                                           FileFlags flags) {
  auto [normalized_path, protocol_name, protocol] = GetNormalizedPath(path);
  if (normalized_path.empty()) {
    return nullptr;
  }
  path = normalized_path;
  if (!flags.Intersects({FileFlag::kRead, FileFlag::kWrite})) {
    return nullptr;
  }
  if (flags.Intersects({FileFlag::kCreate, FileFlag::kReset}) &&
      !flags.IsSet(FileFlag::kWrite)) {
    return nullptr;
  }
  auto protocol_flags = protocol->GetFlags();
  if (flags.IsSet(FileFlag::kRead) &&
      !protocol_flags.IsSet(FileProtocolFlag::kFileRead)) {
    return nullptr;
  }
  if (flags.IsSet(FileFlag::kWrite) &&
      !protocol_flags.IsSet(FileProtocolFlag::kFileWrite)) {
    return nullptr;
  }
  if (flags.IsSet(FileFlag::kCreate) &&
      !protocol_flags.IsSet(FileProtocolFlag::kFileCreate)) {
    return nullptr;
  }
  auto raw_file = protocol->OpenFile(protocol_name, path, flags);
  if (raw_file == nullptr) {
    return nullptr;
  }
  return absl::WrapUnique(new File(std::move(raw_file), flags));
}

std::pair<std::string, std::string> FileSystem::SplitProtocol(
    std::string_view path) const {
  std::string protocol_name;
  std::string protocol_path =
      RemoveProtocol(NormalizePath(path), &protocol_name);
  if (protocol_name.empty()) {
    protocol_name = default_protocol_name_;
  }
  return {std::move(protocol_name), std::move(protocol_path)};
}

std::string FileSystem::GetAbsolutePath(const NamedProtocol& named_protocol,
                                        std::string_view path) {
  if (named_protocol.IsFolder() && !GetHostName(path).empty()) {
    return {};
  }
  if (IsPathAbsolute(path)) {
    return std::string(path);
  }
  std::string current_path = DoGetCurrentFolder(named_protocol);
  if (current_path.empty()) {
    return {};
  }

  // A relative path may start with .. segments, to collapse once joined.
  return NormalizePath(JoinPath(current_path, path));
}

std::tuple<std::string, std::string, FileProtocol*>
FileSystem::GetNormalizedPath(std::string_view path) {
  auto [protocol_name, protocol_path] = SplitProtocol(path);
  auto it = protocol_map_.find(protocol_name);
  if (it == protocol_map_.end()) {
    return {{}, std::move(protocol_name), nullptr};
  }
  const NamedProtocol& named_protocol = it->second;
  std::string absolute_path = GetAbsolutePath(named_protocol, protocol_path);
  if (!absolute_path.empty() && named_protocol.IsFolder()) {
    absolute_path =
        JoinPath(named_protocol.folder, absolute_path, kLocalPathFlags);
  }
  return {std::move(absolute_path), named_protocol.protocol_name,
          named_protocol.protocol};
}

bool FileSystem::GenericCopyFolder(std::string_view from_protocol_name,
                                   FileProtocol* from_protocol,
                                   std::string_view from_path,
                                   std::string_view to_protocol_name,
                                   FileProtocol* to_protocol,
                                   std::string_view to_path) {
  const PathInfo from_info =
      from_protocol->GetPathInfo(from_protocol_name, from_path);
  if (from_info.type != PathType::kFolder) {
    return false;
  }

  // Only a folder the copy creates gets the source's attributes.
  const FileAttributes shared_attribute_flags = Intersect(
      DoGetAttributeFlags(from_protocol), DoGetAttributeFlags(to_protocol));
  const FileAttributes attributes =
      Intersect(from_info.attributes, shared_attribute_flags);
  const bool set_attributes =
      !attributes.IsEmpty() &&
      to_protocol->GetPathInfo(to_protocol_name, to_path).type ==
          PathType::kInvalid;

  // Ensure the folder is created.
  if (!to_protocol->CreateFolder(to_protocol_name, to_path,
                                 FolderMode::kNormal)) {
    return false;
  }

  auto from_files = from_protocol->List(from_protocol_name, from_path, {},
                                        FolderMode::kNormal, PathType::kFile);
  auto from_folders =
      from_protocol->List(from_protocol_name, from_path, {},
                          FolderMode::kNormal, PathType::kFolder);
  for (const auto& from_file : from_files) {
    std::string_view from_file_view =
        RemoveProtocol(std::string_view(from_file));
    std::string to_file = JoinPath(to_path, RemoveFolder(from_file_view));
    if (!GenericCopyFile(from_protocol_name, from_protocol, from_file_view,
                         to_protocol_name, to_protocol, to_file)) {
      return false;
    }
  }
  for (const auto& from_folder : from_folders) {
    std::string_view from_folder_view =
        RemoveProtocol(std::string_view(from_folder));
    std::string to_folder = JoinPath(to_path, RemoveFolder(from_folder_view));
    if (!GenericCopyFolder(from_protocol_name, from_protocol, from_folder_view,
                           to_protocol_name, to_protocol, to_folder)) {
      return false;
    }
  }

  // The attributes are set last, as a read-only folder may stop the copy into
  // it.
  if (set_attributes) {
    return to_protocol->SetAttributes(to_protocol_name, to_path, attributes,
                                      shared_attribute_flags);
  }
  return true;
}

bool FileSystem::GenericCopyFile(std::string_view from_protocol_name,
                                 FileProtocol* from_protocol,
                                 std::string_view from_path,
                                 std::string_view to_protocol_name,
                                 FileProtocol* to_protocol,
                                 std::string_view to_path) {
  auto from_file =
      from_protocol->OpenFile(from_protocol_name, from_path, FileFlag::kRead);
  if (from_file == nullptr) {
    return false;
  }
  auto to_file = to_protocol->OpenFile(
      to_protocol_name, to_path,
      {FileFlag::kCreate, FileFlag::kReset, FileFlag::kWrite});
  if (to_file == nullptr) {
    return false;
  }
  if (!CopyRawFile(from_file.get(), to_file.get())) {
    return false;
  }
  to_file.reset();

  const FileAttributes shared_attribute_flags = Intersect(
      DoGetAttributeFlags(from_protocol), DoGetAttributeFlags(to_protocol));
  if (shared_attribute_flags.IsEmpty()) {
    return true;
  }
  const FileAttributes attributes = Intersect(
      from_protocol->GetPathInfo(from_protocol_name, from_path).attributes,
      shared_attribute_flags);
  return to_protocol->SetAttributes(to_protocol_name, to_path, attributes,
                                    shared_attribute_flags);
}

}  // namespace gb
