// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_FILE_FILE_SYSTEM_H_
#define GB_FILE_FILE_SYSTEM_H_

#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "gb/file/file.h"
#include "gb/file/file_types.h"

namespace gb {

// This class supports a general filesystem interface implemented by one or more
// specific file protocols.
//
// File protocols are not required to support all operations. If an operation is
// not supported by a protocol, it will return a failure.
//
// This class is thread-compatible generally, and thread-safe if protocols are
// not registered or changed during execution. Thread-safety for a specific file
// operation, however, is further dependent on the file protocol used.
class FileSystem final {
 public:
  // TODO: Initialize with a static Create method like the other Game Bits
  //       systems.
  FileSystem();
  FileSystem(const FileSystem&) = delete;
  FileSystem& operator=(const FileSystem&) = delete;
  ~FileSystem();

  // Registers a protocol using its default protocol name(s).
  //
  // The protocol must have at least one default protocol name. If the protocol
  // is null, or the protocol does not define any protocol names, or any of the
  // protocol names are invalid or already registered, this will return false
  // and no protocol will be registered.
  bool Register(std::unique_ptr<FileProtocol> protocol);

  // Registers a protocol with the filesystem against the specified protocol
  // name.
  //
  // If the protocol is null, or the protocol name is invalid or already
  // registered, this will return false and no protocol will be registered.
  bool Register(std::unique_ptr<FileProtocol> protocol,
                const std::string& protocol_name);

  // Registers a protocol with the filesystem against the specified protocol
  // names.
  //
  // There must be at least one protocol name specified, and each name must be
  // non-empty, consisting of ASCII alpha-numeric characters only. If the
  // protocol is null, or no protocol names were specified, or any protocol
  // names are invalid or already registered, this will return false and no
  // protocol will be registered.
  bool Register(std::unique_ptr<FileProtocol> protocol,
                std::vector<std::string> protocol_names);

  // Registers a protocol named `protocol_name` for the folder at `folder_path`,
  // in whatever protocol it is: after Register("mem:/configs", "config"),
  // "config:/disks/a.ozd" names "mem:/configs/disks/a.ozd".
  //
  // Paths are normalized before the folder is joined onto them, so ".." can't
  // reach above the folder. The protocol has the flags and attributes of the
  // folder's protocol, as well as FileProtocolFlag::kCurrentPath: it has a
  // current folder of its own, which starts at its root and is set and used
  // apart from the folder protocol's. A path under it has the canonical path of
  // the same file in the folder's protocol (see GetCanonicalPath()), and the
  // folder's protocol does each copy and move to or from it, as within itself,
  // on the paths as given. Listing returns paths under `protocol_name`.
  //
  // Its root is the folder itself, so deleting or moving its root deletes or
  // moves the folder, after which its paths fail as any missing path does.
  //
  // This fails if `protocol_name` is invalid or already registered, or if
  // `folder_path` isn't a folder (which needs its protocol to support
  // FileProtocolFlag::kInfo).
  bool Register(std::string_view folder_path, std::string_view protocol_name);

  // Returns true if the protocol is registered.
  bool IsRegistered(const std::string& protocol_name) const;

  // Returns all registered protocol names.
  std::vector<std::string> GetProtocolNames() const;

  // Sets which named protocol should also be the default protocol.
  //
  // This will replace any existing default protocol. Returns true if the
  // default protocol was successfully set, or false if the requested protocol
  // is not registered.
  bool SetDefaultProtocol(const std::string& protocol_name);

  // Returns the name of the currently set default protocol, or empty string if
  // no default protocol was set.
  const std::string& GetDefaultProtocolName() const;

  // Returns the protocol flags for the specified protocol.
  //
  // If no protocol is registered with that name, this will return an empty set
  // of flags.
  FileProtocolFlags GetFlags(const std::string& protocol_name) const;

  // Returns the attributes the specified protocol supports (see
  // FileProtocol::GetAttributeFlags()).
  //
  // If no protocol is registered with that name, or it doesn't support
  // FileProtocolFlag::kInfo, this will return an empty set of attributes.
  FileAttributes GetAttributeFlags(std::string_view protocol_name) const;

  // Returns the current folder for the specified protocol.
  //
  // If the protocol is not registered, or the protocol does not support current
  // folders, this will return an empty string. This may also return an empty
  // string if the current folder is outside the protocol (e.g. the protocol is
  // scoped to a sub-folder of the current folder, or a different drive letter
  // on Windows).
  std::string GetCurrentFolder(std::string_view protocol_name);

  // Sets the current folder that affects the current protocol.
  //
  // It is possible that setting the current folder could affect multiple
  // protocols if they share the same current folder. Returns true if the
  // current folder was successfully set, and false if the protocol is not
  // registered, does not support current folders, or could not set it.
  bool SetCurrentFolder(std::string_view path);

  // Lists all files and folders matching the pattern.
  //
  // If the pattern is empty, this will return all matching paths. If a pattern
  // is specified, any '*' in the pattern is treated as zero or more path
  // characters. Letters match as the protocol finds names: in case, unless the
  // protocol ignores case (such as LocalFileProtocol on Windows).
  //
  // If the folder mode is recursive and 'path' is a folder, then all
  // sub-folders of 'path' will also be listed.
  //
  // Returns a list of full paths (including protocol prefix) that are valid and
  // match.
  //
  // ListFolders and ListFiles operate thge same way, but are restricted to
  // returning folders or files respectively.
  std::vector<std::string> List(std::string_view path,
                                std::string_view pattern = {},
                                FolderMode mode = FolderMode::kNormal);
  std::vector<std::string> List(std::string_view path, FolderMode mode) {
    return List(path, {}, mode);
  }
  std::vector<std::string> ListFolders(std::string_view path,
                                       std::string_view pattern = {},
                                       FolderMode mode = FolderMode::kNormal);
  std::vector<std::string> ListFolders(std::string_view path, FolderMode mode) {
    return ListFolders(path, {}, mode);
  }
  std::vector<std::string> ListFiles(std::string_view path,
                                     std::string_view pattern = {},
                                     FolderMode mode = FolderMode::kNormal);
  std::vector<std::string> ListFiles(std::string_view path, FolderMode mode) {
    return ListFiles(path, {}, mode);
  }

  // Lists the files that `path` names, where its file name may be a pattern
  // (see PathMatchesPattern()), as a program takes "src/*.txt" on its command
  // line: the files in its folder (the current folder, for a file name alone)
  // whose names match the file name. A file name that isn't a pattern names
  // just that file, which is looked up as GetPathInfo() does.
  //
  // As in a shell, a file whose name starts with '.' only matches a pattern
  // that starts with '.' too, so "*" leaves out ".gitignore". Only the file
  // name may be a pattern: a path with a pattern in its folder lists nothing.
  //
  // Returns the full paths (including protocol prefix) of the files, sorted by
  // name, or none if the folder doesn't exist or can't be listed.
  std::vector<std::string> ListMatchingFiles(std::string_view path);

  // Creates a folder.
  //
  // If mode is FolderMode::kRecursive, this will attempt to create any missing
  // parent folders as well. Returns true if completely successful, or if the
  // folder already exists. In the case of partial success (some parent folders
  // were created, but not all), this will still return false. If the folder
  // already exists, this will return true.
  bool CreateFolder(std::string_view path,
                    FolderMode mode = FolderMode::kNormal);

  // Deletes a folder.
  //
  // If mode is FolderMode::kRecursive, then this will delete all files and
  // folders underneath 'path' as well. If the the mode is not recursive and the
  // folder is not empty, this will fail and return false. If the path does not
  // exist at all (is not a file or folder), this will return true. This will
  // fail if the path refers to a file, or the deletion failed.
  bool DeleteFolder(std::string_view path,
                    FolderMode mode = FolderMode::kNormal);

  // Deletes a file.
  //
  // If the path does not exist at all (is not a file or folder), this will
  // return true. This will fail if the path refers to a folder, or the deletion
  // failed.
  bool DeleteFile(std::string_view path);

  // Copies contents of one folder to another folder.
  //
  // This will always copy the entire subfolder and file hierarchy. It will copy
  // over any existing files in the destination. Copying files over folders and
  // vice versa is not supported.
  //
  // Files keep their attributes as for CopyFile(). Each folder the copy creates
  // gets its source folder's attributes once everything in it is copied (only
  // those both protocols support, between protocols), while folders that
  // already existed keep their own.
  //
  // If the copy failed or only partially succeeded, this will return false.
  bool CopyFolder(std::string_view from_path, std::string_view to_path);

  // Copies a file to a new path.
  //
  // This will replace any existing file that may be in the new path with the
  // source file. Attempting to copy a file onto a folder will always fail (to
  // copy a file into a folder, use JoinPath(to_path, RemoveFolder(from_path))
  // to create the correct destination).
  //
  // The copy has the source file's attributes. Between protocols, it has the
  // attributes both protocols support (see GetAttributeFlags()), and any others
  // the destination supports are left as they were (none, for a new file).
  // Copying onto a read-only file fails, as it can't be opened for writing (see
  // FileAttribute::kReadOnly). If the attributes can't be set, this fails with
  // the contents already copied.
  bool CopyFile(std::string_view from_path, std::string_view to_path);

  // Moves a folder, with all of its files and subfolders, to a new path.
  //
  // This works as MoveFile() does, except that the protocol must also support
  // FileProtocolFlag::kFolderCreate, and the move fails if `to_path` is inside
  // `from_path`. The root can't be moved.
  bool MoveFolder(std::string_view from_path, std::string_view to_path);

  // Moves a file to a new path.
  //
  // Both paths must be in the same protocol (which may be under different
  // names, or be the folder's protocol of a protocol registered for a folder),
  // and the protocol must support FileProtocolFlag::kMove. This fails
  // if anything is already at `to_path`, or if the folder that would hold it
  // doesn't exist. Moving a file onto itself succeeds without changing it, and
  // a move that only changes case succeeds on a protocol that ignores case.
  //
  // A protocol may also fail a move it can't make without copying, such as
  // one between drives for local files (see LocalFileProtocol). To move
  // between protocols, or where a move fails this way, copy and then delete.
  bool MoveFile(std::string_view from_path, std::string_view to_path);

  // Returns true if the path exists and is accessible (folder can be
  // listed/deleted and file can be opened/deleted).
  //
  // IsValidFolder and IsValidFile operate the same way but will return false if
  // the path is to the wrong type.
  bool IsValidPath(std::string_view path) {
    return GetPathInfo(path).type != PathType::kInvalid;
  }
  bool IsValidFolder(std::string_view path) {
    return GetPathInfo(path).type == PathType::kFolder;
  }
  bool IsValidFile(std::string_view path) {
    return GetPathInfo(path).type == PathType::kFile;
  }

  // Returns information about the specified path.
  //
  // If the path cannot be queried or does not refer to an existing file/folder,
  // the PathInfo type will be PathType::kInvalid.
  //
  // No assumption should be made that a successful file system operation will
  // necessarily result in the expected GetPathInfo response. For instance, a
  // protocol that supports folders only virtually (their existence depends on
  // if they contain files) may choose to always succeed on a CreateFolder
  // call, but may return an invalid path if the empty folder is queried.
  PathInfo GetPathInfo(std::string_view path);

  // Returns the canonical path of `path`: two paths name the same file or
  // folder when their canonical paths are equal, as far as the path's protocol
  // can tell (see FileProtocol::GetCanonicalPath()). Paths spelled differently
  // can have the same canonical path: a relative path and an absolute one, a
  // path with and without the default protocol's name, or a path under two
  // names of one protocol.
  //
  // The canonical path is the path made absolute and normalized, as every call
  // here does, then made canonical by its protocol, with the first name that
  // protocol was registered under (such as "file:/c/src/a" for "c:\src\a" on
  // Windows, with LocalFileProtocol's default names). A protocol that passes
  // each path on to another protocol, such as one registered for a folder,
  // gives the canonical path of the path it passes on. It is only for comparing
  // paths: open the path that was given, as a protocol's canonical paths
  // needn't be paths it opens under any one name.
  //
  // This returns an empty string if the path isn't one the file system can
  // resolve: its protocol isn't registered, or it is relative and its protocol
  // has no current folder. Whether anything is at the path doesn't matter.
  std::string GetCanonicalPath(std::string_view path);

  // Changes the attributes in `mask` of a file or folder to match
  // `attributes`, leaving the others, as one operation.
  //
  // With the default mask, this sets every attribute: SetAttributes(path, {})
  // clears them all. To hide a path, leaving its other attributes:
  // SetAttributes(path, FileAttribute::kHidden, FileAttribute::kHidden). To
  // show it again: SetAttributes(path, {}, FileAttribute::kHidden).
  //
  // Attributes in `mask` that the protocol doesn't support are ignored. This
  // fails if nothing is at the path, the protocol doesn't support both
  // FileProtocolFlag::kInfo and FileProtocolFlag::kFileWrite, or an attribute
  // in both `attributes` and `mask` isn't supported (see GetAttributeFlags()).
  bool SetAttributes(std::string_view path, FileAttributes attributes,
                     FileAttributes mask = kAllFileAttributes);

  // Opens a file given a path and specified file flags.
  //
  // It is undefined behavior if a file is opened more than once. It is also
  // undefined behavior if the file is deleted or moved, or is the source or
  // destination of a copy operation while a file is open.
  //
  // If the file cannot be opened with the requested flags, this will return
  // nullptr.
  std::unique_ptr<File> OpenFile(std::string_view path, FileFlags flags);

  // Writes a file from a string or vector of trivially copyable types.
  //
  // These are convenience wrappers for opening a file, writing the buffer, and
  // closing the file. If a file already exists, it will be overwritten.
  //
  // Returns true if the whole buffer reached the file, or false if any part of
  // the process failed. This may result in a partially created file.
  bool WriteFile(std::string_view path, std::string_view buffer);
  template <typename Type>
  bool WriteFile(std::string_view path, const std::vector<Type>& buffer);
  bool WriteFile(std::string_view path, const void* buffer,
                 int64_t buffer_size);

  // Reads a file into a string or vector of trivially copyable types.
  //
  // Returns false if the file couldn't be opened or read.
  bool ReadFile(std::string_view path, std::string* buffer);
  template <typename Type>
  bool ReadFile(std::string_view path, std::vector<Type>* buffer);

 private:
  struct RegisteredProtocol {
    std::unique_ptr<FileProtocol> protocol;
    std::string canonical_name;  // The first name it was registered under.
  };
  using Protocols = std::vector<RegisteredProtocol>;
  using ProtocolMap = absl::flat_hash_map<std::string, FileProtocol*>;

  // A normalized path, with the protocol name it was given with and that
  // protocol.
  struct NormalizedPath {
    std::string path;  // Empty if the path is invalid.
    std::string protocol_name;
    FileProtocol* protocol = nullptr;
  };

  // Returns the normalized path, the protocol name, and the protocol for the
  // path. If the path is invalid, the normalized path will be empty.
  NormalizedPath GetNormalizedPath(std::string_view path);

  // Returns `path` as it is finally passed on, following each protocol that
  // passes its paths on to another (see FileProtocol::GetForwardedPath()). It
  // is `path` itself if its protocol holds its own files.
  NormalizedPath FollowForwardedPaths(NormalizedPath path);

  // Returns the normalized paths of `from_path` and `to_path`, for a copy or
  // move between them, as they are finally passed on (see
  // FollowForwardedPaths()). So a copy or move that a protocol passes on, such
  // as one in or out of a folder protocol, is done by the protocol it is passed
  // on to, which also refuses a folder copied or moved into itself.
  std::pair<NormalizedPath, NormalizedPath> GetNormalizedPaths(
      std::string_view from_path, std::string_view to_path);

  // Returns the attributes `protocol` supports, which are none if it doesn't
  // support FileProtocolFlag::kInfo.
  static FileAttributes DoGetAttributeFlags(const FileProtocol* protocol);

  bool GenericCopyFolder(std::string_view from_protocol_name,
                         FileProtocol* from_protocol,
                         std::string_view from_path,
                         std::string_view to_protocol_name,
                         FileProtocol* to_protocol, std::string_view to_path);
  bool GenericCopyFile(std::string_view from_protocol_name,
                       FileProtocol* from_protocol, std::string_view from_path,
                       std::string_view to_protocol_name,
                       FileProtocol* to_protocol, std::string_view to_path);

  Protocols protocols_;
  ProtocolMap protocol_map_;
  FileProtocol* default_protocol_ = nullptr;
  std::string default_protocol_name_;
};

inline bool FileSystem::WriteFile(std::string_view path,
                                  std::string_view buffer) {
  return WriteFile(path, buffer.data(), static_cast<int64_t>(buffer.size()));
}

template <typename Type>
inline bool FileSystem::WriteFile(std::string_view path,
                                  const std::vector<Type>& buffer) {
  static_assert(std::is_trivially_copyable_v<Type>,
                "Buffer cannot be written as raw bytes");
  return WriteFile(path, buffer.data(),
                   static_cast<int64_t>(buffer.size() * sizeof(Type)));
}

inline bool FileSystem::WriteFile(std::string_view path, const void* buffer,
                                  int64_t buffer_size) {
  auto file = OpenFile(path, kNewFileFlags);
  if (file == nullptr) {
    return false;
  }
  return file->Write(buffer, buffer_size) == buffer_size && file->Close();
}

inline bool FileSystem::ReadFile(std::string_view path, std::string* buffer) {
  auto file = OpenFile(path, kReadFileFlags);
  if (file == nullptr) {
    return false;
  }
  file->ReadRemainingString(buffer);
  return file->IsValid();
}

template <typename Type>
inline bool FileSystem::ReadFile(std::string_view path,
                                 std::vector<Type>* buffer) {
  auto file = OpenFile(path, kReadFileFlags);
  if (file == nullptr) {
    return false;
  }
  file->ReadRemaining(buffer);
  return file->IsValid();
}

}  // namespace gb

#endif  // GB_FILE_FILE_SYSTEM_H_
