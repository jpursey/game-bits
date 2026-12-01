// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/file/folder_file_protocol.h"

#include "absl/strings/str_cat.h"
#include "absl/strings/strip.h"
#include "gb/file/path.h"
#include "gb/file/raw_file.h"

namespace gb {
namespace internal {

FolderFileProtocol::FolderFileProtocol(FileSystem* file_system,
                                       FileProtocol* protocol,
                                       std::string_view protocol_name,
                                       std::string_view folder)
    : file_system_(file_system),
      protocol_(protocol),
      protocol_name_(protocol_name),
      folder_(folder),
      flags_(protocol->GetFlags() + FileProtocolFlag::kCurrentPath) {}

FileProtocolFlags FolderFileProtocol::GetFlags() const { return flags_; }

std::string FolderFileProtocol::GetCanonicalPath(std::string_view protocol_name,
                                                 std::string_view path) const {
  const std::string folder_path = GetFolderPath(path);
  if (folder_path.empty()) {
    return {};
  }
  return file_system_->GetCanonicalPath(
      absl::StrCat(protocol_name_, ":", folder_path));
}

FileAttributes FolderFileProtocol::GetAttributeFlags() const {
  return protocol_->GetAttributeFlags();
}

PathInfo FolderFileProtocol::DoGetPathInfo(std::string_view protocol_name,
                                           std::string_view path) {
  return protocol_->GetPathInfo(protocol_name_, GetFolderPath(path));
}

bool FolderFileProtocol::DoSetAttributes(std::string_view protocol_name,
                                         std::string_view path,
                                         FileAttributes attributes,
                                         FileAttributes mask) {
  return protocol_->SetAttributes(protocol_name_, GetFolderPath(path),
                                  attributes, mask);
}

std::vector<std::string> FolderFileProtocol::DoList(
    std::string_view protocol_name, std::string_view path,
    std::string_view pattern, FolderMode mode, PathTypes types) {
  std::vector<std::string> paths = protocol_->List(
      protocol_name_, GetFolderPath(path), pattern, mode, types);

  // Each path is listed under `protocol_name` without the folder, keeping the
  // / that follows it.
  const std::string folder_prefix =
      absl::StrCat(protocol_name_, ":", absl::StripSuffix(folder_, "/"));
  for (std::string& listed_path : paths) {
    std::string_view path_in_folder = listed_path;
    if (absl::ConsumePrefix(&path_in_folder, folder_prefix)) {
      listed_path = absl::StrCat(protocol_name, ":", path_in_folder);
    }
  }
  return paths;
}

bool FolderFileProtocol::DoCreateFolder(std::string_view protocol_name,
                                        std::string_view path,
                                        FolderMode mode) {
  return protocol_->CreateFolder(protocol_name_, GetFolderPath(path), mode);
}

bool FolderFileProtocol::DoCopyFolder(std::string_view from_protocol_name,
                                      std::string_view from_path,
                                      std::string_view to_protocol_name,
                                      std::string_view to_path) {
  return protocol_->CopyFolder(protocol_name_, GetFolderPath(from_path),
                               protocol_name_, GetFolderPath(to_path));
}

bool FolderFileProtocol::DoDeleteFolder(std::string_view protocol_name,
                                        std::string_view path,
                                        FolderMode mode) {
  return protocol_->DeleteFolder(protocol_name_, GetFolderPath(path), mode);
}

bool FolderFileProtocol::DoCopyFile(std::string_view from_protocol_name,
                                    std::string_view from_path,
                                    std::string_view to_protocol_name,
                                    std::string_view to_path) {
  return protocol_->CopyFile(protocol_name_, GetFolderPath(from_path),
                             protocol_name_, GetFolderPath(to_path));
}

bool FolderFileProtocol::DoDeleteFile(std::string_view protocol_name,
                                      std::string_view path) {
  return protocol_->DeleteFile(protocol_name_, GetFolderPath(path));
}

bool FolderFileProtocol::DoMoveFolder(std::string_view from_protocol_name,
                                      std::string_view from_path,
                                      std::string_view to_protocol_name,
                                      std::string_view to_path) {
  return protocol_->MoveFolder(protocol_name_, GetFolderPath(from_path),
                               protocol_name_, GetFolderPath(to_path));
}

bool FolderFileProtocol::DoMoveFile(std::string_view from_protocol_name,
                                    std::string_view from_path,
                                    std::string_view to_protocol_name,
                                    std::string_view to_path) {
  return protocol_->MoveFile(protocol_name_, GetFolderPath(from_path),
                             protocol_name_, GetFolderPath(to_path));
}

std::unique_ptr<RawFile> FolderFileProtocol::DoOpenFile(
    std::string_view protocol_name, std::string_view path, FileFlags flags) {
  return protocol_->OpenFile(protocol_name_, GetFolderPath(path), flags);
}

std::string FolderFileProtocol::DoGetCurrentPath(
    std::string_view protocol_name) {
  absl::MutexLock lock(&mutex_);
  return current_path_;
}

bool FolderFileProtocol::DoSetCurrentPath(std::string_view protocol_name,
                                          std::string_view path) {
  if (DoGetPathInfo(protocol_name, path).type != PathType::kFolder) {
    return false;
  }
  absl::MutexLock lock(&mutex_);
  current_path_ = path;
  return true;
}

std::string FolderFileProtocol::GetFolderPath(std::string_view path) const {
  if (!GetHostName(path).empty()) {
    return {};
  }
  return JoinPath(folder_, path, kLocalPathFlags);
}

}  // namespace internal
}  // namespace gb
