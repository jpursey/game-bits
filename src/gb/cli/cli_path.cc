// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/cli/cli_path.h"

#include <memory>

#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "gb/file/file_types.h"
#include "gb/file/local_file_protocol.h"
#include "gb/file/path.h"

namespace gb {

namespace {

// Returns the path in the context's file system of `path`, given on the
// command line: `path` itself, prefixed with the context's protocol if it names
// one and `path` has no protocol of its own.
//
// If the file system doesn't have the protocol that paths given on the command
// line are opened with, this returns a FailedPrecondition error, as that is the
// program's mistake.
absl::StatusOr<std::string> GetFilePath(const ValidatedContext& context,
                                        std::string_view path) {
  const FileSystem* file_system = context.GetPtr<FileSystem>();
  const std::string protocol =
      context.GetValue<std::string>(kKeyCliFileProtocol);
  if (protocol.empty()) {
    if (file_system->GetDefaultProtocolName().empty()) {
      return absl::FailedPreconditionError(
          "paths are opened with the default protocol, which the file system "
          "doesn't have");
    }
  } else if (!file_system->IsRegistered(protocol)) {
    return absl::FailedPreconditionError(
        absl::StrCat("paths are opened with the \"", protocol,
                     "\" protocol, which the file system doesn't have"));
  }
  if (protocol.empty()) {
    return std::string(path);
  }
  std::string path_protocol;
  RemoveProtocol(NormalizePath(path), &path_protocol);
  if (!path_protocol.empty()) {
    return std::string(path);
  }
  return absl::StrCat(protocol, ":", path);
}

// Returns the type of `path`, given on the command line, in the context's file
// system, or an error if it doesn't exist, or the file system doesn't have the
// protocol to open it with.
absl::StatusOr<PathType> GetExistingPathType(const ValidatedContext& context,
                                             std::string_view path) {
  const absl::StatusOr<std::string> file_path = GetFilePath(context, path);
  if (!file_path.ok()) {
    return file_path.status();
  }

  // An empty path would otherwise read as the current folder.
  const PathType type =
      path.empty() ? PathType::kInvalid
                   : context.GetPtr<FileSystem>()->GetPathInfo(*file_path).type;
  if (type == PathType::kInvalid) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\" doesn't exist"));
  }
  return type;
}

// Returns the flags of the protocol that `file_path`, a path in the file
// system, is opened with. A protocol the file system doesn't have has no flags.
FileProtocolFlags GetProtocolFlags(const FileSystem& file_system,
                                   std::string_view file_path) {
  std::string protocol;
  RemoveProtocol(NormalizePath(file_path), &protocol);
  if (protocol.empty()) {
    protocol = file_system.GetDefaultProtocolName();
  }
  return file_system.GetFlags(protocol);
}

absl::Status ValidatePathExists(const ValidatedContext& context,
                                const std::string_view& path) {
  return GetExistingPathType(context, path).status();
}

absl::Status ValidateFileExists(const ValidatedContext& context,
                                const std::string_view& path) {
  const absl::StatusOr<PathType> type = GetExistingPathType(context, path);
  if (!type.ok()) {
    return type.status();
  }
  if (*type != PathType::kFile) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\" isn't a file"));
  }
  return absl::OkStatus();
}

absl::Status ValidateFolderExists(const ValidatedContext& context,
                                  const std::string_view& path) {
  const absl::StatusOr<PathType> type = GetExistingPathType(context, path);
  if (!type.ok()) {
    return type.status();
  }
  if (*type != PathType::kFolder) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\" isn't a folder"));
  }
  return absl::OkStatus();
}

absl::Status ValidateFileOrPatternExists(const ValidatedContext& context,
                                         const std::string_view& path) {
  const absl::StatusOr<std::string> file_path = GetFilePath(context, path);
  if (!file_path.ok()) {
    return file_path.status();
  }
  const std::string normalized_path = NormalizePath(*file_path);
  std::string_view pattern;
  const std::string_view folder =
      RemoveFilename(std::string_view(normalized_path), &pattern);
  if (IsPathPattern(folder)) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\" has a pattern outside its file name"));
  }

  // A path without a pattern names a file, as does one whose pattern was in a
  // segment that normalizing removed ("src/*/..").
  if (!IsPathPattern(pattern)) {
    return ValidateFileExists(context, path);
  }

  // A pattern alone is in the current folder, which is empty.
  FileSystem* file_system = context.GetPtr<FileSystem>();
  if (!file_system->IsValidFolder(folder)) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\"'s folder doesn't exist"));
  }
  if (!GetProtocolFlags(*file_system, normalized_path)
           .IsSet(FileProtocolFlag::kList)) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\"'s folder can't be listed"));
  }
  return absl::OkStatus();
}

absl::Status ValidateFileWritable(const ValidatedContext& context,
                                  const std::string_view& path) {
  const absl::StatusOr<std::string> path_in_file_system =
      GetFilePath(context, path);
  if (!path_in_file_system.ok()) {
    return path_in_file_system.status();
  }

  // A trailing separator is kept, as it says the path is a folder.
  PathFlags failed_flag;
  const std::string file_path = NormalizePath(
      *path_in_file_system, kGenericPathFlags + PathFlag::kAllowTrailingSlash,
      &failed_flag);
  if (!failed_flag.IsEmpty()) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\" isn't a path"));
  }

  // A path that normalizes to nothing ("", "." or "a/..") is the current
  // folder.
  std::string_view filename;
  const std::string_view folder =
      RemoveFilename(std::string_view(file_path), &filename);
  if (file_path.ends_with('/') || filename.empty() || filename == "..") {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\" has no file name"));
  }
  FileSystem* file_system = context.GetPtr<FileSystem>();
  const PathType type = file_system->GetPathInfo(file_path).type;
  if (type == PathType::kFolder) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\" is a folder"));
  }

  // Writing a file that doesn't exist yet creates it.
  const FileProtocolFlags flags = GetProtocolFlags(*file_system, file_path);
  if (!flags.IsSet(FileProtocolFlag::kFileWrite) ||
      (type != PathType::kFile &&
       !flags.IsSet(FileProtocolFlag::kFileCreate))) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\" can't be written"));
  }

  // An existing file's folder exists. A bare file name's folder is empty, which
  // is the current folder.
  if (type != PathType::kFile && !file_system->IsValidFolder(folder)) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\"'s folder doesn't exist"));
  }
  return absl::OkStatus();
}

absl::Status ValidateFileWritableOrFolder(const ValidatedContext& context,
                                          const std::string_view& path) {
  const absl::StatusOr<std::string> file_path = GetFilePath(context, path);
  if (!file_path.ok()) {
    return file_path.status();
  }

  // An empty path would otherwise read as the current folder.
  FileSystem* file_system = context.GetPtr<FileSystem>();
  if (path.empty() ||
      file_system->GetPathInfo(*file_path).type != PathType::kFolder) {
    return ValidateFileWritable(context, path);
  }
  const FileProtocolFlags flags = GetProtocolFlags(*file_system, *file_path);
  if (!flags.IsSet(
          {FileProtocolFlag::kFileWrite, FileProtocolFlag::kFileCreate})) {
    return absl::InvalidArgumentError(
        absl::StrCat("\"", path, "\" can't be written into"));
  }
  return absl::OkStatus();
}

}  // namespace

std::unique_ptr<FileSystem> CreateCliFileSystem() {
  auto file_system = std::make_unique<FileSystem>();
  CHECK(file_system->Register(LocalFileProtocol::CreateOsRoot()));
  CHECK(file_system->SetDefaultProtocol("file"));
  return file_system;
}

const CliValidator<std::string_view> kCliPathExists = {
    .validate = ValidatePathExists,
    .constraints = {&kConstraintCliFileSystem, &kConstraintCliFileProtocol},
};

const CliValidator<std::string_view> kCliFileExists = {
    .validate = ValidateFileExists,
    .constraints = {&kConstraintCliFileSystem, &kConstraintCliFileProtocol},
};

const CliValidator<std::string_view> kCliFolderExists = {
    .validate = ValidateFolderExists,
    .constraints = {&kConstraintCliFileSystem, &kConstraintCliFileProtocol},
};

const CliValidator<std::string_view> kCliFileOrPatternExists = {
    .validate = ValidateFileOrPatternExists,
    .constraints = {&kConstraintCliFileSystem, &kConstraintCliFileProtocol},
};

const CliValidator<std::string_view> kCliFileWritable = {
    .validate = ValidateFileWritable,
    .constraints = {&kConstraintCliFileSystem, &kConstraintCliFileProtocol},
};

const CliValidator<std::string_view> kCliFileWritableOrFolder = {
    .validate = ValidateFileWritableOrFolder,
    .constraints = {&kConstraintCliFileSystem, &kConstraintCliFileProtocol},
};

}  // namespace gb
