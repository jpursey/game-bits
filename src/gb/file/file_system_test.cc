// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/file/file_system.h"

#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "absl/strings/ascii.h"
#include "absl/strings/str_cat.h"
#include "gb/file/memory_file_protocol.h"
#include "gb/file/path.h"
#include "gb/file/raw_file.h"
#include "gb/file/test_protocol.h"
#include "gb/test/test_util.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace gb {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::UnorderedElementsAre;
using ::testing::UnorderedElementsAreArray;

// A protocol that implements current paths whatever flags it is given.
class CurrentPathProtocol : public MemoryFileProtocol {
 public:
  explicit CurrentPathProtocol(FileProtocolFlags flags)
      : MemoryFileProtocol(flags) {}

  int GetCallCount() const { return call_count_; }

 protected:
  std::string DoGetCurrentPath(std::string_view protocol_name) override {
    ++call_count_;
    return current_path_;
  }
  bool DoSetCurrentPath(std::string_view protocol_name,
                        std::string_view path) override {
    ++call_count_;
    current_path_ = path;
    return true;
  }

 private:
  int call_count_ = 0;
  std::string current_path_ = "/";
};

// A protocol where each of `names` has its own files, in a folder of that name,
// as a protocol for drives would.
class FolderPerNameProtocol : public MemoryFileProtocol {
 public:
  explicit FolderPerNameProtocol(
      std::initializer_list<std::string_view> names) {
    for (std::string_view name : names) {
      MemoryFileProtocol::BasicCreateFolder(name, absl::StrCat("/", name));
    }
  }

  std::string GetCanonicalPath(std::string_view protocol_name,
                               std::string_view path) const override {
    return JoinPath(absl::StrCat("/", protocol_name), path);
  }

 protected:
  PathInfo DoGetPathInfo(std::string_view protocol_name,
                         std::string_view path) override {
    return MemoryFileProtocol::DoGetPathInfo(
        protocol_name, GetCanonicalPath(protocol_name, path));
  }
  std::vector<std::string> BasicList(std::string_view protocol_name,
                                     std::string_view path) override {
    std::vector<std::string> paths = MemoryFileProtocol::BasicList(
        protocol_name, GetCanonicalPath(protocol_name, path));
    for (std::string& listed_path : paths) {
      // Removes the name's folder: "a:/a/file" is "a:/file".
      listed_path.erase(protocol_name.size() + 1, protocol_name.size() + 1);
    }
    return paths;
  }
  bool BasicCreateFolder(std::string_view protocol_name,
                         std::string_view path) override {
    return MemoryFileProtocol::BasicCreateFolder(
        protocol_name, GetCanonicalPath(protocol_name, path));
  }
  std::unique_ptr<RawFile> BasicOpenFile(std::string_view protocol_name,
                                         std::string_view path,
                                         FileFlags flags) override {
    return MemoryFileProtocol::BasicOpenFile(
        protocol_name, GetCanonicalPath(protocol_name, path), flags);
  }
  bool BasicMoveFolder(std::string_view from_protocol_name,
                       std::string_view from_path,
                       std::string_view to_protocol_name,
                       std::string_view to_path) override {
    return MemoryFileProtocol::BasicMoveFolder(
        from_protocol_name, GetCanonicalPath(from_protocol_name, from_path),
        to_protocol_name, GetCanonicalPath(to_protocol_name, to_path));
  }
  bool BasicMoveFile(std::string_view from_protocol_name,
                     std::string_view from_path,
                     std::string_view to_protocol_name,
                     std::string_view to_path) override {
    return MemoryFileProtocol::BasicMoveFile(
        from_protocol_name, GetCanonicalPath(from_protocol_name, from_path),
        to_protocol_name, GetCanonicalPath(to_protocol_name, to_path));
  }
};

// A protocol whose paths that differ only in case name the same file, though
// it keeps each name in the case it was given.
class IgnoreCaseProtocol : public MemoryFileProtocol {
 public:
  std::string GetCanonicalPath(std::string_view protocol_name,
                               std::string_view path) const override {
    return absl::AsciiStrToLower(path);
  }
};

// A protocol whose paths that differ only in case name the same file, which it
// keeps in lower case.
class FilesIgnoreCaseProtocol : public FolderPerNameProtocol {
 public:
  FilesIgnoreCaseProtocol() : FolderPerNameProtocol({"mem"}) {}

  std::string GetCanonicalPath(std::string_view protocol_name,
                               std::string_view path) const override {
    return absl::AsciiStrToLower(
        FolderPerNameProtocol::GetCanonicalPath(protocol_name, path));
  }
};

TEST(FileSystemTest, DefaultConstruct) {
  FileSystem file_system;
  EXPECT_THAT(file_system.GetProtocolNames(), IsEmpty());
  EXPECT_EQ(file_system.GetDefaultProtocolName(), "");
}

TEST(FileSystemTest, RegisterDefaultNames) {
  TestProtocol::State state;
  FileSystem file_system;

  EXPECT_FALSE(file_system.Register(std::make_unique<TestProtocol>(&state)));
  EXPECT_EQ(state.protocol, nullptr);
  EXPECT_THAT(file_system.GetProtocolNames(), IsEmpty());

  state.default_names = {"foo", "b@r"};
  EXPECT_FALSE(file_system.Register(std::make_unique<TestProtocol>(&state)));
  EXPECT_EQ(state.protocol, nullptr);
  EXPECT_FALSE(file_system.IsRegistered(state.default_names[0]));
  EXPECT_FALSE(file_system.IsRegistered(state.default_names[1]));
  EXPECT_THAT(file_system.GetProtocolNames(), IsEmpty());

  state.default_names = {"foo", "bar"};
  EXPECT_TRUE(file_system.Register(std::make_unique<TestProtocol>(&state)));
  EXPECT_TRUE(file_system.IsRegistered(state.default_names[0]));
  EXPECT_TRUE(file_system.IsRegistered(state.default_names[1]));
  EXPECT_THAT(file_system.GetProtocolNames(),
              UnorderedElementsAreArray(state.default_names));

  file_system.List("foo:/");
  EXPECT_EQ(state.list_count, 1);
  file_system.List("bar:/");
  EXPECT_EQ(state.list_count, 2);
}

TEST(FileSystemTest, RegisterExplicitName) {
  TestProtocol::State state;
  state.default_names = {"foo", "bar"};
  FileSystem file_system;

  EXPECT_FALSE(
      file_system.Register(std::make_unique<TestProtocol>(&state), "t--t"));
  EXPECT_EQ(state.protocol, nullptr);
  EXPECT_FALSE(file_system.IsRegistered("t--t"));
  EXPECT_THAT(file_system.GetProtocolNames(), IsEmpty());

  EXPECT_FALSE(file_system.Register(std::make_unique<TestProtocol>(&state),
                                    "MixedCase"));
  EXPECT_EQ(state.protocol, nullptr);
  EXPECT_FALSE(file_system.IsRegistered("MixedCase"));
  EXPECT_THAT(file_system.GetProtocolNames(), IsEmpty());

  const std::string valid_name = "abcdefghijklmnopqrstuvwxyz0123456789";
  EXPECT_TRUE(
      file_system.Register(std::make_unique<TestProtocol>(&state), valid_name));
  EXPECT_TRUE(file_system.IsRegistered(valid_name));
  EXPECT_THAT(file_system.GetProtocolNames(), ElementsAre(valid_name));
  EXPECT_FALSE(file_system.IsRegistered(state.default_names[0]));
  EXPECT_FALSE(file_system.IsRegistered(state.default_names[1]));

  TestProtocol::State new_state;
  EXPECT_FALSE(file_system.Register(std::make_unique<TestProtocol>(&new_state),
                                    valid_name));

  file_system.List("foo:/");
  EXPECT_EQ(state.list_count, 0);
  file_system.List("bar:/");
  EXPECT_EQ(state.list_count, 0);
  file_system.List(valid_name + ":/");
  EXPECT_EQ(state.list_count, 1);
}

TEST(FileSystemTest, RegisterNullProtocol) {
  FileSystem file_system;
  EXPECT_FALSE(file_system.Register(nullptr));
  EXPECT_FALSE(file_system.Register(std::unique_ptr<FileProtocol>(), "test"));
}

TEST(FileSystemTest, CurrentFolder) {
  FileSystem file_system;
  auto protocol = std::make_unique<CurrentPathProtocol>(FileProtocolFlags(
      {kReadWriteFileProtocolFlags, FileProtocolFlag::kCurrentPath}));
  CurrentPathProtocol* protocol_ptr = protocol.get();
  ASSERT_TRUE(file_system.Register(std::move(protocol), "mem"));
  EXPECT_EQ(file_system.GetCurrentFolder("mem"), "/");
  EXPECT_TRUE(file_system.SetCurrentFolder("mem:/"));
  EXPECT_EQ(protocol_ptr->GetCallCount(), 2);
}

TEST(FileSystemTest, RelativePathsUseCurrentFolder) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(
      std::make_unique<CurrentPathProtocol>(FileProtocolFlags(
          {kReadWriteFileProtocolFlags, FileProtocolFlag::kCurrentPath})),
      "mem"));
  ASSERT_TRUE(file_system.SetDefaultProtocol("mem"));
  ASSERT_TRUE(file_system.CreateFolder("mem:/a/b", FolderMode::kRecursive));
  ASSERT_TRUE(file_system.WriteFile("mem:/a/b/file-b", "b"));
  ASSERT_TRUE(file_system.WriteFile("mem:/a/file-a", "a"));
  ASSERT_TRUE(file_system.SetCurrentFolder("mem:/a/b"));

  std::string contents;
  EXPECT_TRUE(file_system.ReadFile("file-b", &contents));
  EXPECT_EQ(contents, "b");
  EXPECT_TRUE(file_system.ReadFile("../file-a", &contents));
  EXPECT_EQ(contents, "a");
  EXPECT_TRUE(file_system.ReadFile("mem:../b/./file-b", &contents));
  EXPECT_EQ(contents, "b");
}

TEST(FileSystemTest, CurrentFolderNeedsProtocolSupport) {
  FileSystem file_system;
  auto protocol =
      std::make_unique<CurrentPathProtocol>(kReadWriteFileProtocolFlags);
  CurrentPathProtocol* protocol_ptr = protocol.get();
  ASSERT_TRUE(file_system.Register(std::move(protocol), "mem"));
  EXPECT_EQ(file_system.GetCurrentFolder("mem"), "");
  EXPECT_FALSE(file_system.SetCurrentFolder("mem:/"));
  EXPECT_EQ(protocol_ptr->GetCallCount(), 0);
}

TEST(FileSystemTest, CurrentFolderOfUnregisteredProtocol) {
  FileSystem file_system;
  EXPECT_EQ(file_system.GetCurrentFolder("mem"), "");
  EXPECT_FALSE(file_system.SetCurrentFolder("mem:/"));
}

TEST(FileSystemTest, SetDefaultProtocol) {
  TestProtocol::State state;
  FileSystem file_system;

  EXPECT_TRUE(
      file_system.Register(std::make_unique<TestProtocol>(&state), "test"));

  EXPECT_EQ(file_system.GetDefaultProtocolName(), "");
  file_system.List("/");
  EXPECT_EQ(state.list_count, 0);

  EXPECT_FALSE(file_system.SetDefaultProtocol("foo"));

  EXPECT_TRUE(file_system.SetDefaultProtocol("test"));
  EXPECT_EQ(file_system.GetDefaultProtocolName(), "test");
  file_system.List("/");
  EXPECT_EQ(state.list_count, 1);
}

TEST(FileSystemTest, RegisterProtocolListRequiresInfo) {
  FileSystem file_system;
  TestProtocol::State state;

  state.flags = {FileProtocolFlag::kList, FileProtocolFlag::kFileRead};
  EXPECT_FALSE(
      file_system.Register(std::make_unique<TestProtocol>(&state), "test"));
  EXPECT_EQ(state.protocol, nullptr);
  EXPECT_TRUE(file_system.GetFlags("test").IsEmpty());

  state.flags = {FileProtocolFlag::kList, FileProtocolFlag::kInfo,
                 FileProtocolFlag::kFileRead};
  EXPECT_TRUE(
      file_system.Register(std::make_unique<TestProtocol>(&state), "test"));
  EXPECT_EQ(file_system.GetFlags("test"), state.flags);
}

TEST(FileSystemTest, RegisterProtocolFolderCreateRequiresFileCreate) {
  FileSystem file_system;
  TestProtocol::State state;

  state.flags = {FileProtocolFlag::kFolderCreate, FileProtocolFlag::kFileWrite};
  EXPECT_FALSE(
      file_system.Register(std::make_unique<TestProtocol>(&state), "test"));
  EXPECT_EQ(state.protocol, nullptr);
  EXPECT_TRUE(file_system.GetFlags("test").IsEmpty());

  state.flags = {FileProtocolFlag::kFolderCreate, FileProtocolFlag::kFileCreate,
                 FileProtocolFlag::kFileWrite};
  EXPECT_TRUE(
      file_system.Register(std::make_unique<TestProtocol>(&state), "test"));
  EXPECT_EQ(file_system.GetFlags("test"), state.flags);
}

TEST(FileSystemTest, RegisterProtocolFileCreateRequiresFileWrite) {
  FileSystem file_system;
  TestProtocol::State state;

  state.flags = {FileProtocolFlag::kFileCreate, FileProtocolFlag::kFileRead};
  EXPECT_FALSE(
      file_system.Register(std::make_unique<TestProtocol>(&state), "test"));
  EXPECT_EQ(state.protocol, nullptr);
  EXPECT_TRUE(file_system.GetFlags("test").IsEmpty());

  state.flags = {FileProtocolFlag::kFileCreate, FileProtocolFlag::kFileWrite};
  EXPECT_TRUE(
      file_system.Register(std::make_unique<TestProtocol>(&state), "test"));
  EXPECT_EQ(file_system.GetFlags("test"), state.flags);
}

TEST(FileSystemTest, RegisterProtocolFileReadOrWriteRequired) {
  FileSystem file_system;
  TestProtocol::State state;
  state.flags = {};
  EXPECT_FALSE(
      file_system.Register(std::make_unique<TestProtocol>(&state), "test"));
  EXPECT_EQ(state.protocol, nullptr);
  EXPECT_TRUE(file_system.GetFlags("test").IsEmpty());

  TestProtocol::State success_state_1;
  success_state_1.flags = FileProtocolFlag::kFileRead;
  EXPECT_TRUE(file_system.Register(
      std::make_unique<TestProtocol>(&success_state_1), "success1"));
  EXPECT_EQ(file_system.GetFlags("success1"), success_state_1.flags);

  TestProtocol::State success_state_2;
  success_state_2.flags = FileProtocolFlag::kFileWrite;
  EXPECT_TRUE(file_system.Register(
      std::make_unique<TestProtocol>(&success_state_2), "success2"));
  EXPECT_EQ(file_system.GetFlags("success2"), success_state_2.flags);
}

TEST(FileSystemTest, GetPathInfo) {
  TestProtocol::State state;
  state.paths["/file"] = TestProtocol::PathState::NewFile("1234567890");
  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  EXPECT_EQ(file_system.GetPathInfo("test:file").type, PathType::kInvalid);
  EXPECT_EQ(file_system.GetPathInfo("foo:/file").type, PathType::kInvalid);
  EXPECT_EQ(file_system.GetPathInfo("test:/file").type, PathType::kFile);
  EXPECT_EQ(file_system.GetPathInfo("test:/file").size, 10);
  EXPECT_EQ(file_system.GetPathInfo("test:/folder").type, PathType::kFolder);
  EXPECT_EQ(file_system.GetPathInfo("test:/folder").size, 0);
  EXPECT_EQ(file_system.GetPathInfo("TEST:/.\\abc///..\\folder").type,
            PathType::kFolder);

  state.flags -= FileProtocolFlag::kInfo;
  EXPECT_EQ(file_system.GetPathInfo("test:/folder").type, PathType::kInvalid);
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, GetCanonicalPathOfPathsSpelledDifferently) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(
      std::make_unique<CurrentPathProtocol>(FileProtocolFlags(
          {kReadWriteFileProtocolFlags, FileProtocolFlag::kCurrentPath})),
      std::vector<std::string>{"mem", "alt"}));
  ASSERT_TRUE(file_system.SetDefaultProtocol("mem"));
  ASSERT_TRUE(file_system.SetCurrentFolder("mem:/a"));

  // Nothing needs to be at the path.
  EXPECT_EQ(file_system.GetCanonicalPath("mem:/a/b"), "mem:/a/b");
  EXPECT_EQ(file_system.GetCanonicalPath("/a/b"), "mem:/a/b");
  EXPECT_EQ(file_system.GetCanonicalPath("b"), "mem:/a/b");
  EXPECT_EQ(file_system.GetCanonicalPath("MEM:\\a\\.\\c\\..\\b"), "mem:/a/b");
  EXPECT_EQ(file_system.GetCanonicalPath("alt:/a/b"), "mem:/a/b");
  EXPECT_EQ(file_system.GetCanonicalPath("../a/b"), "mem:/a/b");
  EXPECT_EQ(file_system.GetCanonicalPath("mem:/"), "mem:/");
  EXPECT_NE(file_system.GetCanonicalPath("mem:/a/B"), "mem:/a/b");
}

TEST(FileSystemTest, GetCanonicalPathFromProtocol) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(
      std::make_unique<FolderPerNameProtocol>(
          std::initializer_list<std::string_view>{"a", "b"}),
      std::vector<std::string>{"a", "b"}));
  ASSERT_TRUE(file_system.Register(std::make_unique<IgnoreCaseProtocol>()));

  // Each name of a protocol with its own files has its own canonical paths,
  // under the protocol's first name.
  EXPECT_EQ(file_system.GetCanonicalPath("a:/file"), "a:/a/file");
  EXPECT_EQ(file_system.GetCanonicalPath("b:/file"), "a:/b/file");

  // Paths that differ only in case are the same where the protocol ignores
  // case.
  EXPECT_EQ(file_system.GetCanonicalPath("mem:/Folder/FILE"),
            file_system.GetCanonicalPath("mem:/folder/file"));
}

TEST(FileSystemTest, GetCanonicalPathOfUnresolvedPaths) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));

  // Without a default protocol, a path needs a protocol's name, and a relative
  // path needs a current folder.
  EXPECT_EQ(file_system.GetCanonicalPath("/a"), "");
  EXPECT_EQ(file_system.GetCanonicalPath("other:/a"), "");
  EXPECT_EQ(file_system.GetCanonicalPath("mem:a"), "");
  EXPECT_EQ(file_system.GetCanonicalPath("mem:/a"), "mem:/a");
}

// Holds a file system with a memory protocol, "mem", which has current
// folders and moves, a folder in it, "mem:/configs/disks", and a folder
// protocol for "mem:/configs", "config".
class FolderProtocolTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(file_system_.Register(
        std::make_unique<CurrentPathProtocol>(FileProtocolFlags(
            {kReadWriteFileProtocolFlags, FileProtocolFlag::kCurrentPath,
             FileProtocolFlag::kMove})),
        "mem"));
    ASSERT_TRUE(file_system_.CreateFolder("mem:/configs/disks",
                                          FolderMode::kRecursive));
    ASSERT_TRUE(file_system_.Register("mem:/configs", "config"));
  }

  FileSystem file_system_;
};

TEST_F(FolderProtocolTest, PathsAreInTheFolder) {
  ASSERT_TRUE(file_system_.WriteFile("config:/disks/a.ozd", "a"));
  ASSERT_TRUE(file_system_.WriteFile("mem:/configs/b.ozd", "b"));
  std::string contents;
  EXPECT_TRUE(file_system_.ReadFile("mem:/configs/disks/a.ozd", &contents));
  EXPECT_EQ(contents, "a");
  EXPECT_TRUE(file_system_.ReadFile("config:/b.ozd", &contents));
  EXPECT_EQ(contents, "b");
  EXPECT_EQ(file_system_.GetPathInfo("config:/").type, PathType::kFolder);
  EXPECT_TRUE(file_system_.IsValidFolder("config:/disks"));

  // Nothing above the folder can be reached.
  ASSERT_TRUE(file_system_.WriteFile("mem:/c.ozd", "c"));
  EXPECT_FALSE(file_system_.IsValidPath("config:/../c.ozd"));
  EXPECT_TRUE(file_system_.ReadFile("config:/../b.ozd", &contents));
  EXPECT_EQ(contents, "b");
  EXPECT_FALSE(file_system_.IsValidPath("config://host/b.ozd"));
}

TEST_F(FolderProtocolTest, ListsUnderItsOwnName) {
  ASSERT_TRUE(file_system_.WriteFile("mem:/configs/disks/a.ozd", "a"));
  ASSERT_TRUE(file_system_.WriteFile("mem:/configs/b.ozd", "b"));
  EXPECT_THAT(file_system_.List("config:/", FolderMode::kRecursive),
              UnorderedElementsAre("config:/disks", "config:/disks/a.ozd",
                                   "config:/b.ozd"));
  EXPECT_THAT(file_system_.ListFolders("config:/"),
              ElementsAre("config:/disks"));
  EXPECT_THAT(
      file_system_.ListFiles("config:/", "*.ozd", FolderMode::kRecursive),
      UnorderedElementsAre("config:/disks/a.ozd", "config:/b.ozd"));
}

TEST_F(FolderProtocolTest, IsRegisteredWithTheFolderProtocolsFlags) {
  EXPECT_TRUE(file_system_.IsRegistered("config"));
  EXPECT_THAT(file_system_.GetProtocolNames(),
              UnorderedElementsAre("mem", "config"));
  EXPECT_EQ(file_system_.GetFlags("config"), file_system_.GetFlags("mem"));
  EXPECT_EQ(file_system_.GetAttributeFlags("config"),
            file_system_.GetAttributeFlags("mem"));
}

TEST_F(FolderProtocolTest, RootHasNoAttributes) {
  ASSERT_TRUE(file_system_.SetAttributes("mem:/configs", FileAttribute::kHidden,
                                         FileAttribute::kHidden));
  EXPECT_EQ(file_system_.GetPathInfo("config:/").type, PathType::kFolder);
  EXPECT_TRUE(file_system_.GetPathInfo("config:/").attributes.IsEmpty());
  EXPECT_TRUE(
      file_system_.SetAttributes("config:/", {}, FileAttribute::kHidden));
  EXPECT_FALSE(file_system_.SetAttributes("config:/", FileAttribute::kReadOnly,
                                          FileAttribute::kReadOnly));
  EXPECT_TRUE(file_system_.SetAttributes(
      "config:/disks", FileAttribute::kHidden, FileAttribute::kHidden));
  EXPECT_TRUE(file_system_.GetPathInfo("mem:/configs/disks")
                  .attributes.IsSet(FileAttribute::kHidden));
}

TEST_F(FolderProtocolTest, HasCurrentFolderWhereTheProtocolHasNone) {
  ASSERT_TRUE(file_system_.Register(
      std::make_unique<MemoryFileProtocol>(kReadWriteFileProtocolFlags),
      "plain"));
  ASSERT_TRUE(
      file_system_.CreateFolder("plain:/folder/sub", FolderMode::kRecursive));
  ASSERT_TRUE(file_system_.Register("plain:/folder", "folder"));
  EXPECT_FALSE(
      file_system_.GetFlags("plain").IsSet(FileProtocolFlag::kCurrentPath));
  EXPECT_EQ(file_system_.GetFlags("folder"),
            file_system_.GetFlags("plain") + FileProtocolFlag::kCurrentPath);

  EXPECT_EQ(file_system_.GetCurrentFolder("folder"), "/");
  EXPECT_TRUE(file_system_.SetCurrentFolder("folder:sub"));
  EXPECT_EQ(file_system_.GetCurrentFolder("folder"), "/sub");
  EXPECT_TRUE(file_system_.WriteFile("folder:file", "x"));
  EXPECT_TRUE(file_system_.IsValidFile("plain:/folder/sub/file"));
}

TEST_F(FolderProtocolTest, HasItsOwnCurrentFolder) {
  ASSERT_TRUE(file_system_.CreateFolder("mem:/other"));
  ASSERT_TRUE(file_system_.SetCurrentFolder("mem:/other"));
  EXPECT_EQ(file_system_.GetCurrentFolder("config"), "/");

  EXPECT_TRUE(file_system_.SetCurrentFolder("config:/disks"));
  EXPECT_EQ(file_system_.GetCurrentFolder("config"), "/disks");
  EXPECT_EQ(file_system_.GetCurrentFolder("mem"), "/other");
  ASSERT_TRUE(file_system_.WriteFile("config:a.ozd", "a"));
  EXPECT_TRUE(file_system_.IsValidFile("mem:/configs/disks/a.ozd"));
  EXPECT_TRUE(file_system_.IsValidFile("config:../disks/a.ozd"));

  // The current folder must be a folder.
  EXPECT_FALSE(file_system_.SetCurrentFolder("config:/missing"));
  EXPECT_FALSE(file_system_.SetCurrentFolder("config:a.ozd"));
  EXPECT_EQ(file_system_.GetCurrentFolder("config"), "/disks");

  // It is also the default protocol's current folder, when it is the default.
  ASSERT_TRUE(file_system_.SetDefaultProtocol("config"));
  EXPECT_TRUE(file_system_.IsValidFile("a.ozd"));
  EXPECT_TRUE(file_system_.IsValidFile("/disks/a.ozd"));
  EXPECT_TRUE(file_system_.SetCurrentFolder("/"));
  EXPECT_EQ(file_system_.GetCurrentFolder("config"), "/");
}

TEST_F(FolderProtocolTest, HasTheFolderProtocolsCanonicalPaths) {
  EXPECT_EQ(file_system_.GetCanonicalPath("config:/disks/a.ozd"),
            "mem:/configs/disks/a.ozd");
  EXPECT_EQ(file_system_.GetCanonicalPath("config:/"), "mem:/configs");
}

TEST_F(FolderProtocolTest, CopiesAndMovesWithTheFolderProtocol) {
  ASSERT_TRUE(file_system_.WriteFile("config:/disks/a.ozd", "a"));
  EXPECT_TRUE(file_system_.MoveFile("config:/disks/a.ozd", "mem:/a.ozd"));
  EXPECT_TRUE(file_system_.MoveFile("mem:/a.ozd", "config:/a.ozd"));
  EXPECT_TRUE(file_system_.IsValidFile("mem:/configs/a.ozd"));
  EXPECT_TRUE(file_system_.CopyFolder("config:/disks", "mem:/disks"));
  EXPECT_TRUE(file_system_.IsValidFolder("mem:/disks"));

  // A folder can't be copied or moved into itself, through either name.
  EXPECT_FALSE(file_system_.CopyFolder("config:/", "mem:/configs/sub"));
  EXPECT_FALSE(file_system_.CopyFolder("mem:/configs", "config:/sub"));
  EXPECT_FALSE(
      file_system_.MoveFolder("config:/disks", "mem:/configs/disks/x"));
  EXPECT_FALSE(file_system_.IsValidPath("mem:/configs/sub"));
}

TEST_F(FolderProtocolTest, FolderOfAFolderProtocol) {
  ASSERT_TRUE(file_system_.Register("config:/disks", "disks"));
  ASSERT_TRUE(file_system_.WriteFile("disks:/a.ozd", "a"));
  EXPECT_TRUE(file_system_.IsValidFile("mem:/configs/disks/a.ozd"));
  EXPECT_EQ(file_system_.GetCanonicalPath("disks:/a.ozd"),
            "mem:/configs/disks/a.ozd");
  EXPECT_THAT(file_system_.List("disks:/"), ElementsAre("disks:/a.ozd"));

  // Paths with hosts aren't in either folder, so nothing is copied.
  EXPECT_FALSE(file_system_.CopyFile("config://host/a.ozd", "disks://host/b"));
}

TEST_F(FolderProtocolTest, FolderAtTheRoot) {
  ASSERT_TRUE(file_system_.Register("mem:/", "all"));
  ASSERT_TRUE(file_system_.WriteFile("all:/configs/b.ozd", "b"));
  EXPECT_TRUE(file_system_.IsValidFile("config:/b.ozd"));
  EXPECT_THAT(file_system_.List("all:/"), ElementsAre("all:/configs"));
  EXPECT_EQ(file_system_.GetCanonicalPath("all:/"), "mem:/");
}

TEST_F(FolderProtocolTest, PathsFailOnceTheFolderIsGone) {
  ASSERT_TRUE(file_system_.WriteFile("config:/b.ozd", "b"));
  ASSERT_TRUE(
      file_system_.DeleteFolder("mem:/configs", FolderMode::kRecursive));
  EXPECT_FALSE(file_system_.IsValidPath("config:/"));
  EXPECT_FALSE(file_system_.WriteFile("config:/b.ozd", "b"));
  EXPECT_THAT(file_system_.List("config:/"), IsEmpty());
}

TEST_F(FolderProtocolTest, RegisterFails) {
  ASSERT_TRUE(file_system_.WriteFile("mem:/file", "x"));
  EXPECT_FALSE(file_system_.Register("mem:/missing", "missing"));
  EXPECT_FALSE(file_system_.Register("mem:/file", "file"));
  EXPECT_FALSE(file_system_.Register("other:/configs", "other"));
  EXPECT_FALSE(file_system_.Register("mem:/configs", "Not valid"));
  EXPECT_FALSE(file_system_.Register("mem:/configs", "mem"));
  EXPECT_FALSE(file_system_.Register("mem:/configs", "config"));
  EXPECT_FALSE(
      file_system_.Register(std::make_unique<MemoryFileProtocol>(), "config"));
  EXPECT_THAT(file_system_.GetProtocolNames(),
              UnorderedElementsAre("mem", "config"));

  // The folder's protocol must have path information, to see it is a folder.
  ASSERT_TRUE(file_system_.Register(
      std::make_unique<MemoryFileProtocol>(FileProtocolFlags(
          {FileProtocolFlag::kFileRead, FileProtocolFlag::kFileWrite})),
      "noinfo"));
  EXPECT_FALSE(file_system_.Register("noinfo:/", "folder"));
}

TEST(FileSystemTest, FolderProtocolCopiesAndMovesPathsAsGiven) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<IgnoreCaseProtocol>()));
  ASSERT_TRUE(file_system.CreateFolder("mem:/Configs"));
  ASSERT_TRUE(file_system.Register("mem:/Configs", "config"));
  ASSERT_TRUE(file_system.WriteFile("config:/A.ozd", "a"));
  EXPECT_EQ(file_system.GetCanonicalPath("config:/A.ozd"),
            "mem:/configs/a.ozd");

  // The folder's protocol keeps names in the case they are given, not the
  // case of their canonical paths.
  EXPECT_TRUE(file_system.CopyFile("config:/A.ozd", "mem:/B.ozd"));
  EXPECT_TRUE(file_system.MoveFile("mem:/B.ozd", "config:/C.ozd"));
  EXPECT_TRUE(file_system.CopyFolder("config:/", "mem:/Copy"));
  EXPECT_THAT(file_system.List("mem:/", FolderMode::kRecursive),
              UnorderedElementsAre("mem:/Configs", "mem:/Configs/A.ozd",
                                   "mem:/Configs/C.ozd", "mem:/Copy",
                                   "mem:/Copy/A.ozd", "mem:/Copy/C.ozd"));

  // A folder can't be moved into itself, in any case.
  EXPECT_FALSE(file_system.MoveFolder("config:/", "mem:/configs/sub"));
}

TEST(FileSystemTest, FolderProtocolRefusesAFolderIntoItselfInAnyCase) {
  FileSystem file_system;
  ASSERT_TRUE(
      file_system.Register(std::make_unique<FilesIgnoreCaseProtocol>(), "mem"));
  ASSERT_TRUE(
      file_system.CreateFolder("mem:/Configs/A", FolderMode::kRecursive));
  ASSERT_TRUE(file_system.Register("mem:/Configs", "config"));
  ASSERT_TRUE(file_system.IsValidFolder("config:/a"));

  EXPECT_FALSE(file_system.CopyFolder("config:/A", "config:/a/B"));
  EXPECT_FALSE(file_system.MoveFolder("config:/A", "config:/a/B"));
  EXPECT_FALSE(file_system.IsValidPath("config:/A/B"));
}

TEST(FileSystemTest, GetAttributeFlags) {
  TestProtocol::State state;
  state.attribute_flags = FileAttribute::kHidden;
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  EXPECT_EQ(file_system.GetAttributeFlags("test"), FileAttribute::kHidden);
  EXPECT_TRUE(file_system.GetAttributeFlags("foo").IsEmpty());

  // Attributes are only available with path info.
  state.flags = FileProtocolFlag::kFileRead;
  EXPECT_TRUE(file_system.GetAttributeFlags("test").IsEmpty());
}

TEST(FileSystemTest, GetPathInfoReportsAttributes) {
  TestProtocol::State state;
  state.attribute_flags = kAllFileAttributes;
  state.paths["/file"] = TestProtocol::PathState::NewFile("1234567890");
  state.paths["/file"].SetAttributes(FileAttribute::kReadOnly);
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  EXPECT_EQ(file_system.GetPathInfo("test:/file").attributes,
            FileAttribute::kReadOnly);
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, SetAttributes) {
  TestProtocol::State state;
  state.attribute_flags = FileAttribute::kHidden;
  state.paths["/file"] = TestProtocol::PathState::NewFile("1234567890");
  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  EXPECT_FALSE(file_system.SetAttributes("test:file", FileAttribute::kHidden));
  EXPECT_FALSE(file_system.SetAttributes("foo:/file", FileAttribute::kHidden));
  EXPECT_EQ(state.set_attributes_count, 0);
  EXPECT_FALSE(
      file_system.SetAttributes("test:/invalid", FileAttribute::kHidden));
  EXPECT_EQ(state.set_attributes_count, 1);
  state.ResetCounts();

  // Setting an attribute the protocol doesn't support fails, but one only in
  // the mask is ignored.
  EXPECT_FALSE(
      file_system.SetAttributes("test:/file", FileAttribute::kReadOnly));
  EXPECT_FALSE(file_system.SetAttributes("test:/file", kAllFileAttributes));
  EXPECT_EQ(state.set_attributes_count, 0);
  EXPECT_TRUE(file_system.SetAttributes("test:/file", FileAttribute::kHidden));
  EXPECT_EQ(state.paths["/file"].GetAttributes(), FileAttribute::kHidden);
  EXPECT_TRUE(file_system.SetAttributes("test:/file", FileAttribute::kHidden,
                                        FileAttribute::kHidden));
  EXPECT_TRUE(file_system.SetAttributes("test:/file", FileAttribute::kHidden,
                                        FileAttribute::kReadOnly));
  EXPECT_EQ(state.paths["/file"].GetAttributes(), FileAttribute::kHidden);
  EXPECT_TRUE(file_system.SetAttributes("test:/file", {}));
  EXPECT_TRUE(state.paths["/file"].GetAttributes().IsEmpty());
  EXPECT_TRUE(file_system.SetAttributes("TEST:/.\\abc///..\\folder",
                                        FileAttribute::kHidden));
  EXPECT_EQ(state.paths["/folder"].GetAttributes(), FileAttribute::kHidden);
  EXPECT_EQ(state.basic_set_attributes_count, 3);
  state.ResetCounts();

  // Attributes are only set with both path info and writing.
  state.flags -= FileProtocolFlag::kFileWrite;
  EXPECT_FALSE(file_system.SetAttributes("test:/file", FileAttribute::kHidden));
  state.flags += FileProtocolFlag::kFileWrite;
  state.flags -= {FileProtocolFlag::kInfo, FileProtocolFlag::kList};
  EXPECT_FALSE(file_system.SetAttributes("test:/file", FileAttribute::kHidden));
  EXPECT_EQ(state.set_attributes_count, 0);
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, List) {
  TestProtocol::State state;
  state.paths["/file"] = TestProtocol::PathState::NewFile("1234567890");
  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  state.paths["/folder/file-1"] = TestProtocol::PathState::NewFile("abcde");
  state.paths["/folder/sub-folder"] = TestProtocol::PathState::NewFolder();
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");
  std::vector<std::string> result;

  EXPECT_THAT(file_system.List("test:"), IsEmpty());
  EXPECT_EQ(state.list_count, 0);
  EXPECT_THAT(file_system.List("foo:/"), IsEmpty());
  EXPECT_EQ(state.list_count, 0);
  EXPECT_THAT(file_system.List("test:/"),
              UnorderedElementsAre("test:/file", "test:/folder"));
  EXPECT_THAT(file_system.List("test:/", "fi*"),
              UnorderedElementsAre("test:/file"));
  EXPECT_THAT(file_system.List("test:/", FolderMode::kNormal),
              UnorderedElementsAre("test:/file", "test:/folder"));
  EXPECT_THAT(
      file_system.List("test:/", FolderMode::kRecursive),
      UnorderedElementsAre("test:/file", "test:/folder", "test:/folder/file-1",
                           "test:/folder/sub-folder"));
  EXPECT_THAT(file_system.List("test:/", "fi*", FolderMode::kNormal),
              UnorderedElementsAre("test:/file"));
  EXPECT_THAT(file_system.List("test:/", "fi*", FolderMode::kRecursive),
              UnorderedElementsAre("test:/file", "test:/folder/file-1"));
  EXPECT_THAT(
      file_system.List("TEST:/.\\abc///..\\folder"),
      UnorderedElementsAre("test:/folder/file-1", "test:/folder/sub-folder"));

  state.flags -= FileProtocolFlag::kList;
  EXPECT_THAT(file_system.List("test:/"), IsEmpty());
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, ListFolders) {
  TestProtocol::State state;
  state.paths["/file"] = TestProtocol::PathState::NewFile("1234567890");
  state.paths["/folder-1"] = TestProtocol::PathState::NewFolder();
  state.paths["/folder-2"] = TestProtocol::PathState::NewFolder();
  state.paths["/folder-1/file-1"] = TestProtocol::PathState::NewFile("abcde");
  state.paths["/folder-1/sub-folder-1"] = TestProtocol::PathState::NewFolder();
  state.paths["/folder-1/sub-folder-2"] = TestProtocol::PathState::NewFolder();
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");
  std::vector<std::string> result;

  EXPECT_THAT(file_system.ListFolders("test:"), IsEmpty());
  EXPECT_EQ(state.list_count, 0);
  EXPECT_THAT(file_system.ListFolders("foo:/"), IsEmpty());
  EXPECT_EQ(state.list_count, 0);
  EXPECT_THAT(file_system.ListFolders("test:/"),
              UnorderedElementsAre("test:/folder-1", "test:/folder-2"));
  EXPECT_THAT(file_system.ListFolders("test:/", "*-1"),
              UnorderedElementsAre("test:/folder-1"));
  EXPECT_THAT(file_system.ListFolders("test:/", FolderMode::kNormal),
              UnorderedElementsAre("test:/folder-1", "test:/folder-2"));
  EXPECT_THAT(file_system.ListFolders("test:/", FolderMode::kRecursive),
              UnorderedElementsAre("test:/folder-1", "test:/folder-2",
                                   "test:/folder-1/sub-folder-1",
                                   "test:/folder-1/sub-folder-2"));
  EXPECT_THAT(file_system.ListFolders("test:/", "*-1", FolderMode::kNormal),
              UnorderedElementsAre("test:/folder-1"));
  EXPECT_THAT(
      file_system.ListFolders("test:/", "*-1", FolderMode::kRecursive),
      UnorderedElementsAre("test:/folder-1", "test:/folder-1/sub-folder-1"));
  EXPECT_THAT(file_system.ListFolders("TEST:/.\\abc///..\\folder-1"),
              UnorderedElementsAre("test:/folder-1/sub-folder-1",
                                   "test:/folder-1/sub-folder-2"));

  state.flags -= FileProtocolFlag::kList;
  EXPECT_THAT(file_system.ListFolders("test:/"), IsEmpty());
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, ListFiles) {
  TestProtocol::State state;
  state.paths["/file-1"] = TestProtocol::PathState::NewFile("1234567890");
  state.paths["/file-2"] = TestProtocol::PathState::NewFile("lmnopqrstu");
  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  state.paths["/folder/file-1"] = TestProtocol::PathState::NewFile("abcde");
  state.paths["/folder/file-2"] = TestProtocol::PathState::NewFile("fghij");
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");
  std::vector<std::string> result;

  EXPECT_THAT(file_system.ListFiles("test:"), IsEmpty());
  EXPECT_EQ(state.list_count, 0);
  EXPECT_THAT(file_system.ListFiles("foo:/"), IsEmpty());
  EXPECT_EQ(state.list_count, 0);
  EXPECT_THAT(file_system.ListFiles("test:/"),
              UnorderedElementsAre("test:/file-1", "test:/file-2"));
  EXPECT_THAT(file_system.ListFiles("test:/", "*-1"),
              UnorderedElementsAre("test:/file-1"));
  EXPECT_THAT(file_system.ListFiles("test:/", FolderMode::kNormal),
              UnorderedElementsAre("test:/file-1", "test:/file-2"));
  EXPECT_THAT(
      file_system.ListFiles("test:/", FolderMode::kRecursive),
      UnorderedElementsAre("test:/file-1", "test:/file-2",
                           "test:/folder/file-1", "test:/folder/file-2"));
  EXPECT_THAT(file_system.ListFiles("test:/", "*-1", FolderMode::kNormal),
              UnorderedElementsAre("test:/file-1"));
  EXPECT_THAT(file_system.ListFiles("test:/", "*-1", FolderMode::kRecursive),
              UnorderedElementsAre("test:/file-1", "test:/folder/file-1"));
  EXPECT_THAT(
      file_system.ListFiles("TEST:/.\\abc///..\\folder"),
      UnorderedElementsAre("test:/folder/file-1", "test:/folder/file-2"));

  state.flags -= FileProtocolFlag::kList;
  EXPECT_THAT(file_system.ListFiles("test:/"), IsEmpty());
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, ListMatchingFiles) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(
      std::make_unique<CurrentPathProtocol>(kReadWriteFileProtocolFlags +
                                            FileProtocolFlag::kCurrentPath),
      "mem"));
  ASSERT_TRUE(file_system.SetDefaultProtocol("mem"));
  ASSERT_TRUE(file_system.CreateFolder("/src/sub.txt", FolderMode::kRecursive));
  for (std::string_view path :
       {"/src/b.txt", "/src/a.txt", "/src/c.bin", "/src/.hidden.txt",
        "/src/sub.txt/d.txt", "/top.txt"}) {
    ASSERT_TRUE(file_system.WriteFile(path, ""));
  }

  EXPECT_THAT(file_system.ListMatchingFiles("/src/*.txt"),
              ElementsAre("mem:/src/a.txt", "mem:/src/b.txt"));
  EXPECT_THAT(
      file_system.ListMatchingFiles("mem:/src/*"),
      ElementsAre("mem:/src/a.txt", "mem:/src/b.txt", "mem:/src/c.bin"));
  EXPECT_THAT(file_system.ListMatchingFiles("/src/.*"),
              ElementsAre("mem:/src/.hidden.txt"));
  EXPECT_THAT(file_system.ListMatchingFiles("/src/.hidden.txt"),
              ElementsAre("mem:/src/.hidden.txt"));
  EXPECT_THAT(file_system.ListMatchingFiles("/src/a.txt"),
              ElementsAre("mem:/src/a.txt"));
  EXPECT_THAT(file_system.ListMatchingFiles("\\src\\.\\c*"),
              ElementsAre("mem:/src/c.bin"));
  EXPECT_THAT(file_system.ListMatchingFiles("/src/*/../a.txt"),
              ElementsAre("mem:/src/a.txt"));
  EXPECT_THAT(file_system.ListMatchingFiles("/src/missing.txt"), IsEmpty());
  EXPECT_THAT(file_system.ListMatchingFiles("/src/sub.txt"), IsEmpty());
  EXPECT_THAT(file_system.ListMatchingFiles("/src/*.png"), IsEmpty());
  EXPECT_THAT(file_system.ListMatchingFiles("/missing/*"), IsEmpty());
  EXPECT_THAT(file_system.ListMatchingFiles("/s*/a.txt"), IsEmpty());
  ASSERT_TRUE(file_system.CreateFolder("/s*"));
  ASSERT_TRUE(file_system.WriteFile("/s*/a.txt", ""));
  EXPECT_THAT(file_system.ListMatchingFiles("/s*/a.txt"), IsEmpty());
  EXPECT_THAT(file_system.ListMatchingFiles("other:/src/*"), IsEmpty());
  EXPECT_THAT(file_system.ListMatchingFiles(""), IsEmpty());
  EXPECT_THAT(file_system.ListMatchingFiles("/"), IsEmpty());

  // A file name alone, or a relative path, is in the current folder.
  EXPECT_THAT(file_system.ListMatchingFiles("*"), ElementsAre("mem:/top.txt"));
  ASSERT_TRUE(file_system.SetCurrentFolder("/src"));
  EXPECT_THAT(file_system.ListMatchingFiles("b*"),
              ElementsAre("mem:/src/b.txt"));
  EXPECT_THAT(file_system.ListMatchingFiles("mem:b*"),
              ElementsAre("mem:/src/b.txt"));
  EXPECT_THAT(file_system.ListMatchingFiles("sub.txt/*"),
              ElementsAre("mem:/src/sub.txt/d.txt"));
  EXPECT_THAT(file_system.ListMatchingFiles("../*.txt"),
              ElementsAre("mem:/top.txt"));
}

TEST(FileSystemTest, CreateFolder) {
  TestProtocol::State state;
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  EXPECT_FALSE(file_system.CreateFolder("test:folder"));
  EXPECT_EQ(state.create_folder_count, 0);
  EXPECT_FALSE(file_system.CreateFolder("foo:/folder"));
  EXPECT_EQ(state.create_folder_count, 0);
  EXPECT_TRUE(file_system.CreateFolder("test:/folder-1"));
  EXPECT_EQ(state.paths["/folder-1"].GetType(), PathType::kFolder);
  EXPECT_TRUE(file_system.CreateFolder("test:/folder-2", FolderMode::kNormal));
  EXPECT_EQ(state.paths["/folder-2"].GetType(), PathType::kFolder);
  EXPECT_FALSE(
      file_system.CreateFolder("test:/folder-3/folder-4", FolderMode::kNormal));
  EXPECT_EQ(state.paths["/folder-3"].GetType(), PathType::kInvalid);
  EXPECT_TRUE(file_system.CreateFolder("test:/folder-5/folder-6",
                                       FolderMode::kRecursive));
  EXPECT_EQ(state.paths["/folder-5"].GetType(), PathType::kFolder);
  EXPECT_EQ(state.paths["/folder-5/folder-6"].GetType(), PathType::kFolder);
  EXPECT_TRUE(file_system.CreateFolder("TEST:/.\\abc///..\\folder-7"));
  EXPECT_EQ(state.paths["/folder-7"].GetType(), PathType::kFolder);

  state.flags -= FileProtocolFlag::kFolderCreate;
  EXPECT_FALSE(file_system.CreateFolder("test:/folder-8"));
  EXPECT_EQ(state.paths["/folder-8"].GetType(), PathType::kInvalid);
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, DeleteFolder) {
  TestProtocol::State state;
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  EXPECT_FALSE(file_system.DeleteFolder("test:folder"));
  EXPECT_EQ(state.delete_folder_count, 0);
  EXPECT_FALSE(file_system.DeleteFolder("foo:/folder"));
  EXPECT_EQ(state.delete_folder_count, 0);

  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  state.paths["/folder/file"] = TestProtocol::PathState::NewFile("12345");
  EXPECT_FALSE(file_system.DeleteFolder("test:/folder"));
  EXPECT_EQ(state.paths["/folder"].GetType(), PathType::kFolder);
  EXPECT_FALSE(file_system.DeleteFolder("test:/folder", FolderMode::kNormal));
  EXPECT_EQ(state.paths["/folder"].GetType(), PathType::kFolder);
  EXPECT_TRUE(file_system.DeleteFolder("test:/folder", FolderMode::kRecursive));
  EXPECT_EQ(state.paths["/folder"].GetType(), PathType::kInvalid);

  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  EXPECT_TRUE(file_system.DeleteFolder("test:/folder"));
  EXPECT_EQ(state.paths["/folder"].GetType(), PathType::kInvalid);

  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  EXPECT_TRUE(file_system.DeleteFolder("test:/folder", FolderMode::kNormal));
  EXPECT_EQ(state.paths["/folder"].GetType(), PathType::kInvalid);

  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  EXPECT_TRUE(file_system.DeleteFolder("TEST:/.\\abc///..\\folder"));
  EXPECT_EQ(state.paths["/folder"].GetType(), PathType::kInvalid);

  state.flags -= FileProtocolFlag::kFolderCreate;
  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  EXPECT_FALSE(file_system.DeleteFolder("test:/folder"));
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, DeleteFile) {
  TestProtocol::State state;
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  state.paths["/file"] = TestProtocol::PathState::NewFile("1234567890");
  EXPECT_FALSE(file_system.DeleteFile("test:file"));
  EXPECT_EQ(state.delete_file_count, 0);
  EXPECT_FALSE(file_system.DeleteFile("foo:/file"));
  EXPECT_EQ(state.delete_file_count, 0);
  EXPECT_EQ(state.paths["/file"].GetType(), PathType::kFile);
  EXPECT_TRUE(file_system.DeleteFile("test:/file"));
  EXPECT_EQ(state.paths["/file"].GetType(), PathType::kInvalid);

  state.paths["/file"] = TestProtocol::PathState::NewFile("1234567890");
  EXPECT_TRUE(file_system.DeleteFile("TEST:/.\\abc///..\\file"));
  EXPECT_EQ(state.paths["/file"].GetType(), PathType::kInvalid);

  state.flags -= FileProtocolFlag::kFileCreate;
  state.paths["/file"] = TestProtocol::PathState::NewFile("1234567890");
  EXPECT_FALSE(file_system.DeleteFile("test:/file"));
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, CopyFolder) {
  TestProtocol::State state;
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  state.paths["/folder"] = TestProtocol::PathState::NewFolder();
  state.paths["/folder/sub-folder"] = TestProtocol::PathState::NewFolder();
  state.paths["/folder/file"] = TestProtocol::PathState::NewFile("1234567890");

  EXPECT_FALSE(file_system.CopyFolder("test:folder", "test:/new-folder"));
  EXPECT_EQ(state.copy_folder_count, 0);
  EXPECT_FALSE(file_system.CopyFolder("test:/folder", "test:new-folder"));
  EXPECT_EQ(state.copy_folder_count, 0);
  EXPECT_FALSE(file_system.CopyFolder("foo:/folder", "test:/new-folder"));
  EXPECT_EQ(state.copy_folder_count, 0);
  EXPECT_FALSE(file_system.CopyFolder("test:/folder", "foo:/new-folder"));
  EXPECT_EQ(state.copy_folder_count, 0);
  EXPECT_FALSE(file_system.CopyFolder("test:/", "test:/new-folder"));
  EXPECT_EQ(state.copy_folder_count, 0);
  EXPECT_FALSE(file_system.CopyFolder("test:/folder", "test:/folder"));
  EXPECT_EQ(state.copy_folder_count, 0);
  EXPECT_FALSE(
      file_system.CopyFolder("test:/folder", "test:/folder/sub-folder"));
  EXPECT_EQ(state.copy_folder_count, 0);
  EXPECT_TRUE(file_system.CopyFolder("test:/folder", "test:/new-folder"));
  EXPECT_EQ(state.paths["/new-folder"].GetType(), PathType::kFolder);
  EXPECT_EQ(state.paths["/new-folder/sub-folder"].GetType(), PathType::kFolder);
  EXPECT_EQ(state.paths["/new-folder/file"].GetType(), PathType::kFile);
  EXPECT_TRUE(file_system.CopyFolder("TEST:/.\\abc///..\\folder",
                                     "TEST:/.\\abc///..\\new-folder-2"));
  EXPECT_EQ(state.paths["/new-folder-2"].GetType(), PathType::kFolder);
  EXPECT_EQ(state.paths["/new-folder-2/sub-folder"].GetType(),
            PathType::kFolder);
  EXPECT_EQ(state.paths["/new-folder-2/file"].GetType(), PathType::kFile);

  state.flags -= FileProtocolFlag::kFolderCreate;
  EXPECT_FALSE(file_system.CopyFolder("test:/folder", "test:/new-folder-3"));
  EXPECT_EQ(state.paths["/new-folder-3"].GetType(), PathType::kInvalid);
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, CopyFolderAcrossProtocols) {
  TestProtocol::State state[2];
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state[0]), "test0");
  file_system.Register(std::make_unique<TestProtocol>(&state[1]), "test1");

  state[0].paths["/file"] = TestProtocol::PathState::NewFile("lmnopqrstu");
  state[0].paths["/folder"] = TestProtocol::PathState::NewFolder();
  state[0].paths["/folder/file"] =
      TestProtocol::PathState::NewFile("1234567890");
  state[0].paths["/folder/sub-folder"] = TestProtocol::PathState::NewFolder();
  state[0].paths["/folder/sub-folder/file"] =
      TestProtocol::PathState::NewFile("abcdef");

  state[0].flags -= FileProtocolFlag::kList;
  EXPECT_FALSE(file_system.CopyFolder("test0:/folder", "test1:/folder"));
  EXPECT_EQ(state[0].list_count, 0);
  state[0].flags += FileProtocolFlag::kList;

  state[0].flags -= FileProtocolFlag::kFileRead;
  EXPECT_FALSE(file_system.CopyFolder("test0:/folder", "test1:/folder"));
  EXPECT_EQ(state[0].list_count, 0);
  state[0].flags += FileProtocolFlag::kFileRead;

  state[1].flags -= FileProtocolFlag::kFolderCreate;
  EXPECT_FALSE(file_system.CopyFolder("test0:/folder", "test1:/folder"));
  EXPECT_EQ(state[0].list_count, 0);
  state[1].flags += FileProtocolFlag::kFolderCreate;

  state[0].flags = {FileProtocolFlag::kInfo, FileProtocolFlag::kList,
                    FileProtocolFlag::kFileRead};
  state[1].flags = {FileProtocolFlag::kInfo, FileProtocolFlag::kFolderCreate,
                    FileProtocolFlag::kFileCreate,
                    FileProtocolFlag::kFileWrite};
  EXPECT_TRUE(file_system.CopyFolder("test0:/folder", "test1:/folder"));
  EXPECT_EQ(state[1].paths["/folder"].GetType(), PathType::kFolder);
  EXPECT_EQ(state[1].paths["/folder/file"].GetContents(),
            state[0].paths["/folder/file"].GetContents());
  EXPECT_EQ(state[1].paths["/folder/sub-folder"].GetType(), PathType::kFolder);
  EXPECT_EQ(state[1].paths["/folder/sub-folder/file"].GetContents(),
            state[0].paths["/folder/sub-folder/file"].GetContents());

  state[1].paths.clear();
  state[1].fail_path = "/folder/sub-folder";
  EXPECT_FALSE(file_system.CopyFolder("test0:/folder", "test1:/folder"));
  EXPECT_EQ(state[1].paths["/folder"].GetType(), PathType::kFolder);
  EXPECT_EQ(state[1].paths["/folder/file"].GetContents(),
            state[0].paths["/folder/file"].GetContents());
  EXPECT_EQ(state[1].paths["/folder/sub-folder"].GetType(), PathType::kInvalid);

  state[1].paths.clear();
  state[1].fail_path = "/folder/file";
  EXPECT_FALSE(file_system.CopyFolder("test0:/folder", "test1:/folder"));
  EXPECT_EQ(state[1].paths["/folder"].GetType(), PathType::kFolder);
  EXPECT_EQ(state[1].paths["/folder/file"].GetType(), PathType::kInvalid);

  EXPECT_EQ(state[0].invalid_call_count, 0);
  EXPECT_EQ(state[1].invalid_call_count, 0);
}

TEST(FileSystemTest, CopyAcrossProtocolsKeepsSharedAttributes) {
  TestProtocol::State state[2];
  state[0].attribute_flags = FileAttribute::kHidden;
  state[1].attribute_flags = kAllFileAttributes;
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state[0]), "test0");
  file_system.Register(std::make_unique<TestProtocol>(&state[1]), "test1");

  state[0].paths["/hidden"] = TestProtocol::PathState::NewFile("12345");
  state[0].paths["/hidden"].SetAttributes(FileAttribute::kHidden);
  state[0].paths["/plain"] = TestProtocol::PathState::NewFile("abc");
  state[0].paths["/folder"] = TestProtocol::PathState::NewFolder();
  state[0].paths["/folder"].SetAttributes(FileAttribute::kHidden);
  state[0].paths["/folder/file"] = TestProtocol::PathState::NewFile("xyz");
  state[0].paths["/folder/file"].SetAttributes(FileAttribute::kHidden);
  state[1].paths["/read-only"] = TestProtocol::PathState::NewFile("67890");
  state[1].paths["/read-only"].SetAttributes(FileAttribute::kReadOnly);
  state[1].paths["/hidden"] = TestProtocol::PathState::NewFile("67890");
  state[1].paths["/hidden"].SetAttributes(FileAttribute::kHidden);
  state[1].paths["/existing"] = TestProtocol::PathState::NewFolder();

  EXPECT_TRUE(file_system.CopyFile("test0:/hidden", "test1:/new-file"));
  EXPECT_EQ(state[1].paths["/new-file"].GetAttributes(),
            FileAttribute::kHidden);

  // Attributes only the destination supports are kept, and shared ones are
  // replaced.
  EXPECT_TRUE(file_system.CopyFile("test0:/hidden", "test1:/read-only"));
  EXPECT_EQ(state[1].paths["/read-only"].GetAttributes(), kAllFileAttributes);
  EXPECT_TRUE(file_system.CopyFile("test0:/plain", "test1:/hidden"));
  EXPECT_TRUE(state[1].paths["/hidden"].GetAttributes().IsEmpty());

  // Only folders the copy creates get the source's attributes.
  EXPECT_TRUE(file_system.CopyFolder("test0:/folder", "test1:/new-folder"));
  EXPECT_EQ(state[1].paths["/new-folder"].GetAttributes(),
            FileAttribute::kHidden);
  EXPECT_EQ(state[1].paths["/new-folder/file"].GetAttributes(),
            FileAttribute::kHidden);
  EXPECT_TRUE(file_system.CopyFolder("test0:/folder", "test1:/existing"));
  EXPECT_TRUE(state[1].paths["/existing"].GetAttributes().IsEmpty());
  EXPECT_EQ(state[1].paths["/existing/file"].GetAttributes(),
            FileAttribute::kHidden);

  // Nothing more is done when no attributes are shared.
  state[1].attribute_flags = FileAttribute::kReadOnly;
  state[1].ResetCounts();
  EXPECT_TRUE(file_system.CopyFile("test0:/hidden", "test1:/new-file-2"));
  EXPECT_TRUE(file_system.CopyFolder("test0:/folder", "test1:/new-folder-2"));
  EXPECT_TRUE(state[1].paths["/new-file-2"].GetAttributes().IsEmpty());
  EXPECT_TRUE(state[1].paths["/new-folder-2"].GetAttributes().IsEmpty());
  EXPECT_EQ(state[1].set_attributes_count, 0);

  EXPECT_EQ(state[0].invalid_call_count, 0);
  EXPECT_EQ(state[1].invalid_call_count, 0);
}

TEST(FileSystemTest, CopyFile) {
  TestProtocol::State state;
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  state.paths["/file"] = TestProtocol::PathState::NewFile("1234567890");

  EXPECT_FALSE(file_system.CopyFile("test:file", "test:/new-file"));
  EXPECT_EQ(state.copy_file_count, 0);
  EXPECT_FALSE(file_system.CopyFile("test:/file", "test:new-file"));
  EXPECT_EQ(state.copy_file_count, 0);
  EXPECT_FALSE(file_system.CopyFile("foo:/file", "test:/new-file"));
  EXPECT_EQ(state.copy_file_count, 0);
  EXPECT_FALSE(file_system.CopyFile("test:/file", "foo:/new-file"));
  EXPECT_EQ(state.copy_file_count, 0);
  EXPECT_TRUE(file_system.CopyFile("test:/file", "test:/new-file"));
  EXPECT_EQ(state.paths["/new-file"].GetContents(),
            state.paths["/file"].GetContents());
  EXPECT_TRUE(file_system.CopyFile("TEST:/.\\abc///..\\file",
                                   "TEST:/.\\abc///..\\new-file-2"));
  EXPECT_EQ(state.paths["/new-file-2"].GetContents(),
            state.paths["/file"].GetContents());

  state.flags -= FileProtocolFlag::kFileCreate;
  EXPECT_FALSE(file_system.CopyFile("test:/file", "test:/new-file-3"));
  EXPECT_EQ(state.paths["/new-file-3"].GetType(), PathType::kInvalid);
  EXPECT_EQ(state.invalid_call_count, 0);
}

TEST(FileSystemTest, CopyBetweenNamesWithTheirOwnFiles) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(
      std::make_unique<FolderPerNameProtocol>(
          std::initializer_list<std::string_view>{"a", "b"}),
      std::vector<std::string>{"a", "b"}));
  ASSERT_TRUE(file_system.CreateFolder("a:/folder"));
  ASSERT_TRUE(file_system.WriteFile("a:/folder/file", "12345"));
  EXPECT_FALSE(file_system.IsValidPath("b:/folder"));

  // Each copy is under its own name.
  std::string contents;
  EXPECT_TRUE(file_system.CopyFile("a:/folder/file", "b:/file"));
  ASSERT_TRUE(file_system.ReadFile("b:/file", &contents));
  EXPECT_EQ(contents, "12345");
  EXPECT_FALSE(file_system.IsValidPath("a:/file"));

  // The same path under another name isn't the same folder.
  ASSERT_TRUE(file_system.CreateFolder("b:/folder"));
  EXPECT_TRUE(file_system.CopyFolder("a:/folder", "b:/folder/sub"));
  ASSERT_TRUE(file_system.ReadFile("b:/folder/sub/file", &contents));
  EXPECT_EQ(contents, "12345");
  EXPECT_FALSE(file_system.IsValidPath("a:/folder/sub"));
  EXPECT_FALSE(file_system.CopyFolder("a:/folder", "a:/folder/sub"));

  // A file copied onto itself keeps its contents.
  EXPECT_TRUE(file_system.CopyFile("b:/file", "b:/file"));
  ASSERT_TRUE(file_system.ReadFile("b:/file", &contents));
  EXPECT_EQ(contents, "12345");
}

TEST(FileSystemTest, RegisterProtocolMoveRequiresFileCreate) {
  FileSystem file_system;
  EXPECT_FALSE(file_system.Register(
      std::make_unique<MemoryFileProtocol>(kReadOnlyFileProtocolFlags +
                                           FileProtocolFlag::kMove),
      "test"));
  EXPECT_FALSE(file_system.IsRegistered("test"));
  EXPECT_TRUE(
      file_system.Register(std::make_unique<MemoryFileProtocol>(
                               kReadOnlyFileProtocolFlags +
                               FileProtocolFlags{FileProtocolFlag::kFileWrite,
                                                 FileProtocolFlag::kFileCreate,
                                                 FileProtocolFlag::kMove}),
                           "test"));
}

TEST(FileSystemTest, MoveNeedsProtocolSupport) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(
      std::make_unique<MemoryFileProtocol>(kReadWriteFileProtocolFlags),
      "nomove"));
  ASSERT_TRUE(file_system.Register(
      std::make_unique<MemoryFileProtocol>(MemoryFileProtocol::kDefaultFlags -
                                           FileProtocolFlag::kFolderCreate),
      "nofolders"));
  ASSERT_TRUE(file_system.CreateFolder("nomove:/folder"));
  ASSERT_TRUE(file_system.WriteFile("nomove:/file", "12345"));
  ASSERT_TRUE(file_system.WriteFile("nofolders:/file", "12345"));

  EXPECT_FALSE(file_system.MoveFile("nomove:/file", "nomove:/moved"));
  EXPECT_FALSE(file_system.MoveFolder("nomove:/folder", "nomove:/moved"));
  EXPECT_FALSE(file_system.IsValidPath("nomove:/moved"));

  // Files move without folder support.
  EXPECT_TRUE(file_system.MoveFile("nofolders:/file", "nofolders:/moved"));
  EXPECT_TRUE(file_system.IsValidFile("nofolders:/moved"));
}

TEST(FileSystemTest, MoveAcrossProtocolsFails) {
  FileSystem file_system;
  ASSERT_TRUE(
      file_system.Register(std::make_unique<MemoryFileProtocol>(), "a"));
  ASSERT_TRUE(
      file_system.Register(std::make_unique<MemoryFileProtocol>(), "b"));
  ASSERT_TRUE(file_system.CreateFolder("a:/folder"));
  ASSERT_TRUE(file_system.WriteFile("a:/file", "12345"));

  EXPECT_FALSE(file_system.MoveFile("a:/file", "b:/file"));
  EXPECT_FALSE(file_system.MoveFolder("a:/folder", "b:/folder"));
  EXPECT_FALSE(file_system.MoveFile("a:/file", "c:/file"));
  EXPECT_TRUE(file_system.IsValidFile("a:/file"));
  EXPECT_TRUE(file_system.IsValidFolder("a:/folder"));
  EXPECT_FALSE(file_system.IsValidPath("b:/file"));
  EXPECT_FALSE(file_system.IsValidPath("b:/folder"));
}

TEST(FileSystemTest, MoveNormalizesPaths) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  ASSERT_TRUE(file_system.WriteFile("mem:/file", "12345"));
  EXPECT_FALSE(file_system.MoveFile("mem:file", "mem:/moved"));
  EXPECT_FALSE(file_system.MoveFile("mem:/file", "mem:moved"));
  EXPECT_TRUE(file_system.MoveFile("MEM:/.\\abc///..\\file",
                                   "MEM:/.\\abc///..\\moved"));
  EXPECT_TRUE(file_system.IsValidFile("mem:/moved"));
  EXPECT_FALSE(file_system.IsValidPath("mem:/file"));
}

TEST(FileSystemTest, MoveChangesCaseWhereTheProtocolIgnoresIt) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<IgnoreCaseProtocol>()));
  ASSERT_TRUE(file_system.CreateFolder("mem:/folder"));
  ASSERT_TRUE(file_system.WriteFile("mem:/folder/file", "12345"));

  EXPECT_TRUE(file_system.MoveFile("mem:/folder/file", "mem:/folder/FILE"));
  EXPECT_TRUE(file_system.MoveFolder("mem:/folder", "mem:/Folder"));
  EXPECT_THAT(file_system.List("mem:/", FolderMode::kRecursive),
              UnorderedElementsAre("mem:/Folder", "mem:/Folder/FILE"));
}

TEST(FileSystemTest, MoveBetweenNamesWithTheirOwnFiles) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(
      std::make_unique<FolderPerNameProtocol>(
          std::initializer_list<std::string_view>{"a", "b"}),
      std::vector<std::string>{"a", "b"}));
  ASSERT_TRUE(file_system.CreateFolder("a:/folder"));
  ASSERT_TRUE(file_system.WriteFile("a:/folder/file", "12345"));
  ASSERT_TRUE(file_system.CreateFolder("b:/folder"));

  // The same path under another name isn't the same folder, so a folder can
  // move into the one under the other name, but not into itself.
  EXPECT_FALSE(file_system.MoveFolder("a:/folder", "a:/folder/sub"));
  EXPECT_FALSE(file_system.MoveFolder("a:/folder", "b:/folder"));
  EXPECT_TRUE(file_system.MoveFolder("a:/folder", "b:/folder/sub"));
  EXPECT_FALSE(file_system.IsValidPath("a:/folder"));
  std::string contents;
  ASSERT_TRUE(file_system.ReadFile("b:/folder/sub/file", &contents));
  EXPECT_EQ(contents, "12345");

  EXPECT_TRUE(file_system.MoveFile("b:/folder/sub/file", "a:/file"));
  EXPECT_FALSE(file_system.IsValidPath("b:/folder/sub/file"));
  ASSERT_TRUE(file_system.ReadFile("a:/file", &contents));
  EXPECT_EQ(contents, "12345");
}

TEST(FileSystemTest, CopyFilesAcrossProtocols) {
  TestProtocol::State state[2];
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state[0]), "test0");
  file_system.Register(std::make_unique<TestProtocol>(&state[1]), "test1");

  state[0].paths["/file"] = TestProtocol::PathState::NewFile("1234567890");

  state[0].flags -= FileProtocolFlag::kFileRead;
  EXPECT_FALSE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(state[0].open_file_count, 0);
  EXPECT_EQ(state[1].open_file_count, 0);
  state[0].flags += FileProtocolFlag::kFileRead;

  state[1].flags -= FileProtocolFlag::kFileWrite;
  EXPECT_FALSE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(state[0].open_file_count, 0);
  EXPECT_EQ(state[1].open_file_count, 0);
  state[1].flags += FileProtocolFlag::kFileWrite;

  state[0].open_fail_path = "/file";
  EXPECT_FALSE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(state[0].open_file_count, 1);
  EXPECT_EQ(state[1].open_file_count, 0);
  state[0].open_fail_path.clear();
  state[0].ResetCounts();

  state[1].open_fail_path = "/file";
  EXPECT_FALSE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(state[0].open_file_count, 1);
  EXPECT_EQ(state[1].open_file_count, 1);
  EXPECT_EQ(state[1].paths["/file"].GetType(), PathType::kInvalid);
  state[1].open_fail_path.clear();
  state[0].ResetCounts();
  state[1].ResetCounts();

  state[1].io_fail_path = "/file";
  EXPECT_FALSE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(state[0].open_file_count, 1);
  EXPECT_EQ(state[1].open_file_count, 1);
  EXPECT_EQ(state[1].paths["/file"].GetType(), PathType::kFile);
  EXPECT_THAT(state[1].paths["/file"].GetContents(), IsEmpty());
  state[1].io_fail_path.clear();
  state[0].ResetCounts();
  state[1].ResetCounts();

  auto* to_file_state = state[1].paths["/file"].GetFile();
  to_file_state->fail_flush = true;
  EXPECT_FALSE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(to_file_state->flush_count, 1);
  to_file_state->fail_flush = false;
  state[0].ResetCounts();
  state[1].ResetCounts();

  // A failed read fails the copy, rather than ending it as if the whole file
  // was copied.
  auto* from_file_state = state[0].paths["/file"].GetFile();
  from_file_state->fail_read_after = 5;
  EXPECT_FALSE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(from_file_state->read_count, 1);
  from_file_state->fail_read_after = -1;
  state[0].ResetCounts();
  state[1].ResetCounts();

  EXPECT_TRUE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(state[1].paths["/file"].GetType(), PathType::kFile);
  EXPECT_EQ(state[1].paths["/file"].GetContents(),
            state[0].paths["/file"].GetContents());

  // Generate a random string long enough to require multiple read/write
  // operations. True randomness is unimportant here, but we make sure that no
  // two adjacent characters are equal to better detect off-by-one errors.
  std::string text = GenerateTestString(kRawFileCopyBufferSize * 3);
  state[0].paths["/file"] =
      TestProtocol::PathState::NewFile(text.substr(0, kRawFileCopyBufferSize));
  state[1].paths.clear();
  EXPECT_TRUE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(state[1].paths["/file"].GetContents(),
            state[0].paths["/file"].GetContents());

  state[0].paths["/file"] = TestProtocol::PathState::NewFile(
      text.substr(0, kRawFileCopyBufferSize + 1));
  state[1].paths.clear();
  EXPECT_TRUE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(state[1].paths["/file"].GetContents(),
            state[0].paths["/file"].GetContents());

  state[0].paths["/file"] = TestProtocol::PathState::NewFile(
      text.substr(0, kRawFileCopyBufferSize * 2));
  state[1].paths.clear();
  EXPECT_TRUE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(state[1].paths["/file"].GetContents(),
            state[0].paths["/file"].GetContents());

  state[0].paths["/file"] = TestProtocol::PathState::NewFile(
      text.substr(0, kRawFileCopyBufferSize * 2 + 1));
  state[1].paths.clear();
  EXPECT_TRUE(file_system.CopyFile("test0:/file", "test1:/file"));
  EXPECT_EQ(state[1].paths["/file"].GetContents(),
            state[0].paths["/file"].GetContents());

  EXPECT_EQ(state[0].invalid_call_count, 0);
  EXPECT_EQ(state[1].invalid_call_count, 0);
}

TEST(FileSystemTest, OpenFile) {
  TestProtocol::State state;
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  state.paths["/file"] = TestProtocol::PathState::NewFile("1234567890");

  EXPECT_EQ(file_system.OpenFile("test:file", FileFlag::kRead), nullptr);
  EXPECT_EQ(file_system.OpenFile("foo:/file", FileFlag::kRead), nullptr);
  EXPECT_EQ(file_system.OpenFile("test:/file", {}), nullptr);
  EXPECT_EQ(
      file_system.OpenFile("test:/file", {FileFlag::kRead, FileFlag::kReset}),
      nullptr);
  EXPECT_EQ(
      file_system.OpenFile("test:/file", {FileFlag::kRead, FileFlag::kCreate}),
      nullptr);

  state.flags -= FileProtocolFlag::kFileRead;
  EXPECT_EQ(file_system.OpenFile("test:/file", FileFlag::kRead), nullptr);
  state.flags += FileProtocolFlag::kFileRead;

  state.flags -= FileProtocolFlag::kFileWrite;
  EXPECT_EQ(file_system.OpenFile("test:/file", FileFlag::kWrite), nullptr);
  state.flags += FileProtocolFlag::kFileWrite;

  state.flags -= FileProtocolFlag::kFileCreate;
  EXPECT_EQ(
      file_system.OpenFile("test:/file", {FileFlag::kCreate, FileFlag::kWrite}),
      nullptr);
  state.flags += FileProtocolFlag::kFileCreate;

  state.open_fail_path = "/file";
  EXPECT_EQ(file_system.OpenFile("test:/file", FileFlag::kRead), nullptr);
  state.open_fail_path.clear();

  state.flags = {FileProtocolFlag::kInfo, FileProtocolFlag::kFileRead};
  EXPECT_NE(file_system.OpenFile("test:/file", FileFlag::kRead), nullptr);

  state.flags = {FileProtocolFlag::kInfo, FileProtocolFlag::kFileWrite};
  EXPECT_NE(
      file_system.OpenFile("test:/file", {FileFlag::kReset, FileFlag::kWrite}),
      nullptr);

  state.flags = {FileProtocolFlag::kInfo, FileProtocolFlag::kFileCreate,
                 FileProtocolFlag::kFileWrite};
  EXPECT_NE(
      file_system.OpenFile("test:/file", {FileFlag::kCreate, FileFlag::kReset,
                                          FileFlag::kWrite}),
      nullptr);
}

TEST(FileSystemTest, WriteFile) {
  TestProtocol::State state;
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  EXPECT_TRUE(file_system.WriteFile("test:/file", "12345"));
  auto* file_state = state.paths["/file"].GetFile();
  ASSERT_NE(file_state, nullptr);
  EXPECT_EQ(file_state->contents, "12345");
  EXPECT_EQ(file_state->flush_count, 1);
  EXPECT_EQ(file_state->file, nullptr);

  EXPECT_TRUE(file_system.WriteFile("test:/file", std::vector<char>{'a', 'b'}));
  EXPECT_EQ(file_state->contents, "ab");
  EXPECT_EQ(file_state->flush_count, 1);

  EXPECT_TRUE(file_system.WriteFile("test:/file", "abc", 3));
  EXPECT_EQ(file_state->contents, "abc");
  EXPECT_EQ(file_state->flush_count, 1);

  file_state->fail_write_after = 3;
  EXPECT_FALSE(file_system.WriteFile("test:/file", "12345"));
  EXPECT_EQ(file_state->contents, "123");
  EXPECT_EQ(file_state->flush_count, 0);
  file_state->fail_write_after = -1;

  // Every write succeeds, but doesn't reach the file, as when it was buffered.
  file_state->fail_flush = true;
  EXPECT_FALSE(file_system.WriteFile("test:/file", "12345"));
  EXPECT_EQ(file_state->flush_count, 1);
  EXPECT_FALSE(file_system.WriteFile("test:/file", std::vector<char>{'a'}));
  EXPECT_EQ(file_state->flush_count, 1);
  EXPECT_FALSE(file_system.WriteFile("test:/file", "abc", 3));
  EXPECT_EQ(file_state->flush_count, 1);
  file_state->fail_flush = false;

  EXPECT_EQ(state.invalid_call_count, 0);
  EXPECT_EQ(file_state->invalid_call_count, 0);
}

TEST(FileSystemTest, ReadFile) {
  TestProtocol::State state;
  FileSystem file_system;
  file_system.Register(std::make_unique<TestProtocol>(&state), "test");

  state.paths["/file"] = TestProtocol::PathState::NewFile("12345");
  auto* file_state = state.paths["/file"].GetFile();
  std::string contents;
  std::vector<char> vector_contents;

  EXPECT_TRUE(file_system.ReadFile("test:/file", &contents));
  EXPECT_EQ(contents, "12345");
  EXPECT_TRUE(file_system.ReadFile("test:/file", &vector_contents));
  EXPECT_THAT(vector_contents, ElementsAre('1', '2', '3', '4', '5'));

  EXPECT_FALSE(file_system.ReadFile("test:/missing", &contents));
  EXPECT_FALSE(file_system.ReadFile("test:/missing", &vector_contents));

  file_state->fail_read_after = 3;
  EXPECT_FALSE(file_system.ReadFile("test:/file", &contents));
  EXPECT_THAT(contents, IsEmpty());
  EXPECT_FALSE(file_system.ReadFile("test:/file", &vector_contents));
  EXPECT_THAT(vector_contents, IsEmpty());
  file_state->fail_read_after = -1;

  EXPECT_EQ(state.invalid_call_count, 0);
  EXPECT_EQ(file_state->invalid_call_count, 0);
}

}  // namespace
}  // namespace gb
