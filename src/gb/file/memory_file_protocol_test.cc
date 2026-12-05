// Copyright (c) 2020 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/file/memory_file_protocol.h"

#include <optional>
#include <string>

#include "absl/strings/str_cat.h"
#include "absl/time/time.h"
#include "gb/base/fake_clock.h"
#include "gb/file/common_protocol_test.h"
#include "gb/file/file_system.h"
#include "gb/file/raw_file.h"
#include "gb/test/thread_tester.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace gb {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::Values;

std::unique_ptr<FileProtocol> MemoryFileProtocolFactory(
    const CommonProtocolTestInit& init) {
  return init.DefaultInit(std::make_unique<MemoryFileProtocol>());
}

std::unique_ptr<FileProtocol> MemoryFileProtocolFactory_PreventDelete(
    const CommonProtocolTestInit& init) {
  return init.DefaultInit(std::make_unique<MemoryFileProtocol>(
      MemoryFileProtocol::kDefaultFlags,
      MemoryFileProtocol::ReadOnlyFlag::kPreventDelete));
}

INSTANTIATE_TEST_SUITE_P(MemoryFileProtocolTest, CommonProtocolTest,
                         Values(MemoryFileProtocolFactory,
                                MemoryFileProtocolFactory_PreventDelete));

TEST(MemoryFileProtocolTest, Construct) {
  MemoryFileProtocol protocol;
  EXPECT_EQ(protocol.GetFlags(),
            kReadWriteFileProtocolFlags + FileProtocolFlag::kMove);
  EXPECT_EQ(protocol.GetAttributeFlags(),
            FileAttributes({FileAttribute::kReadOnly, FileAttribute::kHidden}));
  EXPECT_THAT(protocol.GetDefaultNames(), ElementsAre("mem"));

  const FileProtocolFlags flags = {FileProtocolFlag::kInfo,
                                   FileProtocolFlag::kFileRead};
  EXPECT_EQ(MemoryFileProtocol(flags).GetFlags(), flags);
}

TEST(MemoryFileProtocolTest, DeleteOpenFile) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  auto file = file_system.OpenFile("mem:/file", kNewFileFlags);
  EXPECT_NE(file, nullptr);
  auto other_file = file_system.OpenFile("mem:/file", kReadFileFlags);
  EXPECT_NE(other_file, nullptr);
  EXPECT_FALSE(file_system.DeleteFile("mem:/file"));
  EXPECT_EQ(file_system.GetPathInfo("mem:/file").type, PathType::kFile);
  file.reset();
  EXPECT_FALSE(file_system.DeleteFile("mem:/file"));
  other_file.reset();
  EXPECT_TRUE(file_system.DeleteFile("mem:/file"));
  EXPECT_EQ(file_system.GetPathInfo("mem:/file").type, PathType::kInvalid);
}

TEST(MemoryFileProtocolTest, MoveOpenFile) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  ASSERT_TRUE(file_system.CreateFolder("mem:/folder"));
  auto file = file_system.OpenFile("mem:/folder/file", kNewFileFlags);
  EXPECT_NE(file, nullptr);
  auto other_file = file_system.OpenFile("mem:/folder/file", kReadFileFlags);
  EXPECT_NE(other_file, nullptr);
  EXPECT_FALSE(file_system.MoveFile("mem:/folder/file", "mem:/folder/moved"));
  EXPECT_FALSE(file_system.MoveFolder("mem:/folder", "mem:/moved"));
  EXPECT_EQ(file_system.GetPathInfo("mem:/folder/file").type, PathType::kFile);
  EXPECT_EQ(file_system.GetPathInfo("mem:/moved").type, PathType::kInvalid);
  file.reset();
  EXPECT_FALSE(file_system.MoveFile("mem:/folder/file", "mem:/folder/moved"));
  EXPECT_FALSE(file_system.MoveFolder("mem:/folder", "mem:/moved"));
  other_file.reset();
  EXPECT_TRUE(file_system.MoveFile("mem:/folder/file", "mem:/folder/moved"));
  EXPECT_TRUE(file_system.MoveFolder("mem:/folder", "mem:/moved"));
  EXPECT_EQ(file_system.GetPathInfo("mem:/moved/moved").type, PathType::kFile);
}

TEST(MemoryFileProtocolTest, MoveIsCaseSensitive) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  ASSERT_TRUE(file_system.WriteFile("mem:/file", "12345"));
  ASSERT_TRUE(file_system.WriteFile("mem:/FILE", "abcde"));
  EXPECT_FALSE(file_system.MoveFile("mem:/file", "mem:/FILE"));
  EXPECT_TRUE(file_system.MoveFile("mem:/file", "mem:/File"));
  std::string contents;
  ASSERT_TRUE(file_system.ReadFile("mem:/File", &contents));
  EXPECT_EQ(contents, "12345");
  EXPECT_EQ(file_system.GetPathInfo("mem:/file").type, PathType::kInvalid);
}

TEST(MemoryFileProtocolTest, OpenAnOpenFile) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  auto writer = file_system.OpenFile("mem:/file", kNewFileFlags);
  ASSERT_NE(writer, nullptr);
  auto reader_1 = file_system.OpenFile("mem:/file", kReadFileFlags);
  ASSERT_NE(reader_1, nullptr);
  auto reader_2 = file_system.OpenFile("mem:/file", kReadFileFlags);
  ASSERT_NE(reader_2, nullptr);

  // Each open file sees what another wrote once it is flushed, and keeps a
  // position of its own.
  EXPECT_EQ(writer->WriteString("12345"), 5);
  EXPECT_TRUE(writer->Flush());
  EXPECT_EQ(reader_1->ReadString(2), "12");
  EXPECT_EQ(reader_2->ReadRemainingString(), "12345");
  EXPECT_EQ(writer->WriteString("67"), 2);
  EXPECT_TRUE(writer->Flush());
  EXPECT_EQ(reader_1->ReadRemainingString(), "34567");
  EXPECT_EQ(reader_2->ReadRemainingString(), "67");
}

TEST(MemoryFileProtocolTest, ResetAnOpenFile) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  ASSERT_TRUE(file_system.WriteFile("mem:/file", "1234567890"));
  auto file = file_system.OpenFile("mem:/file", kReadWriteFileFlags);
  ASSERT_NE(file, nullptr);
  EXPECT_EQ(file->ReadString(4), "1234");

  // Opening the file with kReset empties it under the open file, which reads
  // nothing past the new end, and fills the gap with zeros when it writes.
  auto reset_file = file_system.OpenFile("mem:/file", kOverwriteFileFlags);
  ASSERT_NE(reset_file, nullptr);
  EXPECT_EQ(file_system.GetPathInfo("mem:/file").size, 0);
  EXPECT_EQ(file->ReadString(2), "");
  EXPECT_EQ(file->GetPosition(), 4);
  EXPECT_EQ(file->WriteString("ab"), 2);
  EXPECT_TRUE(file->Flush());
  std::string contents;
  ASSERT_TRUE(file_system.ReadFile("mem:/file", &contents));
  EXPECT_EQ(contents, std::string("\0\0\0\0ab", 6));
}

TEST(MemoryFileProtocolTest, ReadRemainingOfAResetFile) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  ASSERT_TRUE(file_system.WriteFile("mem:/file", "1234567890"));
  auto file = file_system.OpenFile("mem:/file", kReadWriteFileFlags);
  ASSERT_NE(file, nullptr);
  EXPECT_EQ(file->ReadString(4), "1234");

  // Reading the rest of a file another open file emptied reads nothing, and
  // moves this one to the new end.
  auto reset_file = file_system.OpenFile("mem:/file", kOverwriteFileFlags);
  ASSERT_NE(reset_file, nullptr);
  EXPECT_EQ(file->ReadRemainingString(), "");
  EXPECT_EQ(file->GetPosition(), 0);
  EXPECT_EQ(file->WriteString("cd"), 2);
  EXPECT_TRUE(file->Flush());
  std::string contents;
  ASSERT_TRUE(file_system.ReadFile("mem:/file", &contents));
  EXPECT_EQ(contents, "cd");
}

TEST(MemoryFileProtocolTest, ReadAndWriteOnSeparateThreads) {
  GB_SKIP_WITHOUT_THREADS();
  static constexpr int kWriteCount = 1000;
  static constexpr std::string_view kChunk = "01234567";
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  auto writer = file_system.OpenFile("mem:/file", kNewFileFlags);
  ASSERT_NE(writer, nullptr);
  auto reader = file_system.OpenFile("mem:/file", kReadFileFlags);
  ASSERT_NE(reader, nullptr);

  // Each write is whole when another open file reads it, so the reader only
  // ever sees whole chunks.
  ThreadTester tester;
  tester.Run("writer", [&writer]() {
    for (int i = 0; i < kWriteCount; ++i) {
      if (writer->WriteString(kChunk) != static_cast<int64_t>(kChunk.size())) {
        return false;
      }
    }
    return true;
  });
  tester.Run("reader", [&reader]() {
    for (int i = 0; i < kWriteCount; ++i) {
      if (reader->SeekBegin() != 0) {
        return false;
      }
      const std::string contents = reader->ReadRemainingString();
      for (int j = 0; j < static_cast<int>(contents.size());
           j += static_cast<int>(kChunk.size())) {
        if (contents.compare(j, kChunk.size(), kChunk) != 0) {
          return false;
        }
      }
    }
    return true;
  });
  EXPECT_TRUE(tester.Complete()) << tester.GetResultString();
  EXPECT_EQ(file_system.GetPathInfo("mem:/file").size,
            kWriteCount * static_cast<int64_t>(kChunk.size()));
}

TEST(MemoryFileProtocolTest, FileInvalidAfterClose) {
  auto file_system = std::make_unique<FileSystem>();
  ASSERT_TRUE(file_system->Register(std::make_unique<MemoryFileProtocol>()));

  std::unique_ptr<File> files[4] = {};
  int i = 0;
  for (auto& file : files) {
    file = file_system->OpenFile(absl::StrCat("mem:/file-", i),
                                 kNewFileFlags + FileFlag::kRead);
    ASSERT_NE(file, nullptr);
    ASSERT_EQ(file->WriteString("1234567890"), 10);
    EXPECT_EQ(file->SeekBegin(), 0);
    ++i;
  }
  file_system.reset();

  EXPECT_EQ(files[0]->SeekEnd(), -1);
  EXPECT_EQ(files[1]->SeekTo(5), -1);
  EXPECT_THAT(files[2]->ReadString(10), IsEmpty());
  EXPECT_EQ(files[3]->WriteString("abcdefghij"), 0);
}

TEST(MemoryFileProtocolTest, CreateFolderUnderMissingHost) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  EXPECT_FALSE(
      file_system.CreateFolder("mem://host/a", FolderMode::kRecursive));
}

TEST(MemoryFileProtocolTest, ResetFileHasNoSize) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  ASSERT_TRUE(file_system.WriteFile("mem:/file", "12345"));
  auto file =
      file_system.OpenFile("mem:/file", {FileFlag::kWrite, FileFlag::kReset});
  ASSERT_NE(file, nullptr);
  file.reset();
  EXPECT_EQ(file_system.GetPathInfo("mem:/file").size, 0);
}

TEST(MemoryFileProtocolTest, CopyMissingFolderAcrossProtocols) {
  FileSystem file_system;
  ASSERT_TRUE(
      file_system.Register(std::make_unique<MemoryFileProtocol>(), "a"));
  ASSERT_TRUE(
      file_system.Register(std::make_unique<MemoryFileProtocol>(), "b"));
  ASSERT_TRUE(file_system.WriteFile("a:/file", "12345"));
  EXPECT_FALSE(file_system.CopyFolder("a:/missing", "b:/missing"));
  EXPECT_EQ(file_system.GetPathInfo("b:/missing").type, PathType::kInvalid);
  EXPECT_FALSE(file_system.CopyFolder("a:/file", "b:/file"));
  EXPECT_EQ(file_system.GetPathInfo("b:/file").type, PathType::kInvalid);
}

TEST(MemoryFileProtocolTest, CopyWithinProtocolWithTwoNames) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>(),
                                   std::vector<std::string>{"a", "b"}));
  ASSERT_TRUE(file_system.CreateFolder("a:/folder"));
  ASSERT_TRUE(file_system.WriteFile("a:/folder/file", "12345"));

  // The same file under both names isn't truncated by copying it to itself.
  file_system.CopyFile("a:/folder/file", "b:/folder/file");
  std::string contents;
  ASSERT_TRUE(file_system.ReadFile("a:/folder/file", &contents));
  EXPECT_EQ(contents, "12345");

  // A folder can't be copied into itself, under either name.
  EXPECT_FALSE(file_system.CopyFolder("a:/folder", "b:/folder/sub"));

  // Copies under the other name work as they do under one name.
  EXPECT_TRUE(file_system.CopyFile("a:/folder/file", "b:/copy"));
  ASSERT_TRUE(file_system.ReadFile("a:/copy", &contents));
  EXPECT_EQ(contents, "12345");
}

TEST(MemoryFileProtocolTest, DeleteReadOnlyFile) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  ASSERT_TRUE(file_system.CreateFolder("mem:/folder"));
  ASSERT_TRUE(file_system.WriteFile("mem:/file", "12345"));
  ASSERT_TRUE(file_system.WriteFile("mem:/folder/file", "abcde"));
  ASSERT_TRUE(file_system.SetAttributes("mem:/file", FileAttribute::kReadOnly));
  ASSERT_TRUE(
      file_system.SetAttributes("mem:/folder/file", FileAttribute::kReadOnly));

  EXPECT_TRUE(file_system.DeleteFile("mem:/file"));
  EXPECT_FALSE(file_system.IsValidPath("mem:/file"));
  EXPECT_TRUE(file_system.DeleteFolder("mem:/folder", FolderMode::kRecursive));
  EXPECT_FALSE(file_system.IsValidPath("mem:/folder"));
}

TEST(MemoryFileProtocolTest, PreventDeleteReadOnlyFile) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>(
      MemoryFileProtocol::kDefaultFlags,
      MemoryFileProtocol::ReadOnlyFlag::kPreventDelete)));
  ASSERT_TRUE(file_system.CreateFolder("mem:/folder"));
  ASSERT_TRUE(file_system.WriteFile("mem:/file", "12345"));
  ASSERT_TRUE(file_system.WriteFile("mem:/folder/a", "abcde"));
  ASSERT_TRUE(file_system.WriteFile("mem:/folder/b", "fghij"));
  ASSERT_TRUE(file_system.SetAttributes("mem:/file", FileAttribute::kReadOnly));
  ASSERT_TRUE(
      file_system.SetAttributes("mem:/folder/b", FileAttribute::kReadOnly));

  EXPECT_FALSE(file_system.DeleteFile("mem:/file"));
  EXPECT_TRUE(file_system.IsValidFile("mem:/file"));

  // A recursive delete stops at the read-only file, having deleted what came
  // before it.
  EXPECT_FALSE(file_system.DeleteFolder("mem:/folder", FolderMode::kRecursive));
  EXPECT_FALSE(file_system.IsValidPath("mem:/folder/a"));
  EXPECT_TRUE(file_system.IsValidFile("mem:/folder/b"));

  ASSERT_TRUE(
      file_system.SetAttributes("mem:/folder/b", {}, FileAttribute::kReadOnly));
  EXPECT_TRUE(file_system.DeleteFolder("mem:/folder", FolderMode::kRecursive));
  EXPECT_FALSE(file_system.IsValidPath("mem:/folder"));
}

TEST(MemoryFileProtocolTest, ReadOnlyFolderPreventsNothing) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>(
      MemoryFileProtocol::kDefaultFlags,
      MemoryFileProtocol::ReadOnlyFlag::kPreventDelete)));
  ASSERT_TRUE(file_system.CreateFolder("mem:/folder"));
  ASSERT_TRUE(file_system.WriteFile("mem:/folder/file", "12345"));
  ASSERT_TRUE(
      file_system.SetAttributes("mem:/folder", FileAttribute::kReadOnly));

  EXPECT_TRUE(file_system.WriteFile("mem:/folder/file", "abcde"));
  EXPECT_TRUE(file_system.WriteFile("mem:/folder/new", "fghij"));
  EXPECT_TRUE(file_system.CreateFolder("mem:/folder/sub"));
  EXPECT_TRUE(file_system.MoveFile("mem:/folder/new", "mem:/folder/moved"));
  EXPECT_TRUE(file_system.DeleteFile("mem:/folder/moved"));
  EXPECT_TRUE(file_system.DeleteFolder("mem:/folder", FolderMode::kRecursive));
  EXPECT_FALSE(file_system.IsValidPath("mem:/folder"));
}

TEST(MemoryFileProtocolTest, HiddenPreventsNothing) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>(
      MemoryFileProtocol::kDefaultFlags,
      MemoryFileProtocol::ReadOnlyFlag::kPreventDelete)));
  ASSERT_TRUE(file_system.CreateFolder("mem:/folder"));
  ASSERT_TRUE(file_system.WriteFile("mem:/folder/file", "12345"));
  ASSERT_TRUE(file_system.WriteFile("mem:/source", "source"));
  ASSERT_TRUE(file_system.SetAttributes("mem:/folder", FileAttribute::kHidden));
  ASSERT_TRUE(
      file_system.SetAttributes("mem:/folder/file", FileAttribute::kHidden));

  EXPECT_TRUE(file_system.WriteFile("mem:/folder/file", "abcde"));
  EXPECT_TRUE(file_system.CopyFile("mem:/source", "mem:/folder/file"));
  std::string contents;
  EXPECT_TRUE(file_system.ReadFile("mem:/folder/file", &contents));
  EXPECT_EQ(contents, "source");
  EXPECT_TRUE(
      file_system.SetAttributes("mem:/folder/file", FileAttribute::kHidden));
  EXPECT_TRUE(file_system.MoveFile("mem:/folder/file", "mem:/folder/moved"));
  EXPECT_TRUE(file_system.DeleteFile("mem:/folder/moved"));
  EXPECT_TRUE(file_system.MoveFolder("mem:/folder", "mem:/moved"));
  EXPECT_TRUE(file_system.DeleteFolder("mem:/moved"));
  EXPECT_FALSE(file_system.IsValidPath("mem:/moved"));
}

TEST(MemoryFileProtocolTest, SetAttributesOnOpenFile) {
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>()));
  auto file = file_system.OpenFile("mem:/file", kNewFileFlags);
  ASSERT_NE(file, nullptr);

  // The open file can still be written.
  EXPECT_TRUE(file_system.SetAttributes(
      "mem:/file", {FileAttribute::kReadOnly, FileAttribute::kHidden}));
  EXPECT_EQ(file->WriteString("12345"), 5);
  file.reset();
  std::string contents;
  ASSERT_TRUE(file_system.ReadFile("mem:/file", &contents));
  EXPECT_EQ(contents, "12345");
  EXPECT_EQ(file_system.OpenFile("mem:/file", kWriteFileFlags), nullptr);
}

TEST(MemoryFileProtocolTest, ModifiedTimes) {
  FakeClock clock;
  const absl::Time created = absl::FromUnixNanos(1'000'000'000'123);
  clock.SetTime(created);
  FileSystem file_system;
  ASSERT_TRUE(file_system.Register(std::make_unique<MemoryFileProtocol>(
      MemoryFileProtocol::kDefaultFlags, MemoryFileProtocol::ReadOnlyFlags{},
      &clock)));
  ASSERT_TRUE(file_system.CreateFolder("mem:/folder"));
  ASSERT_TRUE(file_system.WriteFile("mem:/file", "12345"));
  EXPECT_EQ(file_system.GetPathInfo("mem:/file").modified_time, created);
  EXPECT_EQ(file_system.GetPathInfo("mem:/folder").modified_time, std::nullopt);
  EXPECT_EQ(file_system.GetPathInfo("mem:/").modified_time, std::nullopt);

  // Reading, opening for writing, writing nothing, and changing attributes
  // don't change it.
  clock.AdvanceTime(absl::Seconds(10));
  std::string contents;
  ASSERT_TRUE(file_system.ReadFile("mem:/file", &contents));
  ASSERT_TRUE(file_system.SetAttributes("mem:/file", FileAttribute::kHidden));
  auto file = file_system.OpenFile("mem:/file", kWriteFileFlags);
  ASSERT_NE(file, nullptr);
  ASSERT_EQ(file->Write(contents.data(), 0), 0);
  EXPECT_EQ(file_system.GetPathInfo("mem:/file").modified_time, created);

  // Writing does, while the file is open.
  clock.AdvanceTime(absl::Seconds(10));
  const absl::Time written = clock.GetTime();
  ASSERT_EQ(file->WriteString("abc"), 3);
  EXPECT_EQ(file_system.GetPathInfo("mem:/file").modified_time, written);
  file.reset();

  // So does resetting it, without writing.
  clock.AdvanceTime(absl::Seconds(10));
  const absl::Time reset = clock.GetTime();
  ASSERT_NE(
      file_system.OpenFile("mem:/file", {FileFlag::kWrite, FileFlag::kReset}),
      nullptr);
  EXPECT_EQ(file_system.GetPathInfo("mem:/file").modified_time, reset);

  // A moved file keeps its time, and a copy's is when it was written.
  clock.AdvanceTime(absl::Seconds(10));
  ASSERT_TRUE(file_system.MoveFile("mem:/file", "mem:/moved"));
  ASSERT_TRUE(file_system.CopyFile("mem:/moved", "mem:/copy"));
  EXPECT_EQ(file_system.GetPathInfo("mem:/moved").modified_time, reset);
  EXPECT_EQ(file_system.GetPathInfo("mem:/copy").modified_time,
            clock.GetTime());
}

TEST(MemoryFileProtocolTest, RelativePathsAreRejected) {
  MemoryFileProtocol protocol;
  EXPECT_EQ(protocol.GetPathInfo("mem", "").type, PathType::kInvalid);
  EXPECT_FALSE(protocol.CreateFolder("mem", "folder", FolderMode::kNormal));
  EXPECT_EQ(protocol.OpenFile("mem", "file", kNewFileFlags), nullptr);
  EXPECT_THAT(protocol.List("mem", "", {}, FolderMode::kRecursive,
                            {PathType::kFile, PathType::kFolder}),
              IsEmpty());
}

TEST(MemoryFileProtocolTest, PathsThatAreNotNormalizedAreRejected) {
  MemoryFileProtocol protocol;
  ASSERT_TRUE(protocol.CreateFolder("mem", "/a", FolderMode::kNormal));
  for (std::string_view path :
       {"/a/", "/a/.", "/a/./b", "/a/../b", "/a//b", "/a\\b", "/..", "//"}) {
    EXPECT_FALSE(protocol.CreateFolder("mem", path, FolderMode::kNormal))
        << path;
    EXPECT_EQ(protocol.GetPathInfo("mem", path).type, PathType::kInvalid)
        << path;
  }
  EXPECT_THAT(protocol.List("mem", "/", {}, FolderMode::kRecursive,
                            {PathType::kFile, PathType::kFolder}),
              ElementsAre("mem:/a"));
}

}  // namespace
}  // namespace gb
