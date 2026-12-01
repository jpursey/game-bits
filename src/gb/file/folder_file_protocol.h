// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_FILE_FOLDER_FILE_PROTOCOL_H_
#define GB_FILE_FOLDER_FILE_PROTOCOL_H_

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "absl/synchronization/mutex.h"
#include "gb/file/file_protocol.h"
#include "gb/file/file_system.h"
#include "gb/file/file_types.h"

namespace gb {
namespace internal {

// A protocol for a folder of another protocol, which
// FileSystem::Register(folder_path, protocol_name) creates (see there).
//
// Each call is passed to the folder's protocol, with the folder joined onto the
// path. The exceptions are the current path, which this keeps itself, and its
// canonical paths, which are the file system's canonical paths for the paths
// it passes on.
//
// This class is thread-safe if the folder's protocol is.
class FolderFileProtocol final : public FileProtocol {
 public:
  // `protocol` holds the folder at `folder`, an absolute normalized path given
  // with its name `protocol_name`. Both `file_system` and `protocol` must
  // outlive this.
  FolderFileProtocol(FileSystem* file_system, FileProtocol* protocol,
                     std::string_view protocol_name, std::string_view folder);

  FileProtocolFlags GetFlags() const override;
  std::string GetCanonicalPath(std::string_view protocol_name,
                               std::string_view path) const override;
  FileAttributes GetAttributeFlags() const override;

 protected:
  PathInfo DoGetPathInfo(std::string_view protocol_name,
                         std::string_view path) override;
  bool DoSetAttributes(std::string_view protocol_name, std::string_view path,
                       FileAttributes attributes, FileAttributes mask) override;
  std::vector<std::string> DoList(std::string_view protocol_name,
                                  std::string_view path,
                                  std::string_view pattern, FolderMode mode,
                                  PathTypes types) override;
  bool DoCreateFolder(std::string_view protocol_name, std::string_view path,
                      FolderMode mode) override;
  bool DoCopyFolder(std::string_view from_protocol_name,
                    std::string_view from_path,
                    std::string_view to_protocol_name,
                    std::string_view to_path) override;
  bool DoDeleteFolder(std::string_view protocol_name, std::string_view path,
                      FolderMode mode) override;
  bool DoCopyFile(std::string_view from_protocol_name,
                  std::string_view from_path, std::string_view to_protocol_name,
                  std::string_view to_path) override;
  bool DoDeleteFile(std::string_view protocol_name,
                    std::string_view path) override;
  bool DoMoveFolder(std::string_view from_protocol_name,
                    std::string_view from_path,
                    std::string_view to_protocol_name,
                    std::string_view to_path) override;
  bool DoMoveFile(std::string_view from_protocol_name,
                  std::string_view from_path, std::string_view to_protocol_name,
                  std::string_view to_path) override;
  std::unique_ptr<RawFile> DoOpenFile(std::string_view protocol_name,
                                      std::string_view path,
                                      FileFlags flags) override;
  std::string DoGetCurrentPath(std::string_view protocol_name) override;
  bool DoSetCurrentPath(std::string_view protocol_name,
                        std::string_view path) override;

 private:
  // Returns the path in the folder's protocol of `path`, or an empty string
  // (which the folder's protocol rejects) if it has a host.
  std::string GetFolderPath(std::string_view path) const;

  FileSystem* const file_system_;
  FileProtocol* const protocol_;
  const std::string protocol_name_;
  const std::string folder_;

  // The start of each path the folder's protocol lists in the folder: its name
  // and the folder, without a trailing /.
  const std::string list_prefix_;

  absl::Mutex mutex_;
  std::string current_path_ ABSL_GUARDED_BY(mutex_) = "/";
};

}  // namespace internal
}  // namespace gb

#endif  // GB_FILE_FOLDER_FILE_PROTOCOL_H_
