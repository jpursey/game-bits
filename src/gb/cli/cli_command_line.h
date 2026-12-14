// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_CLI_CLI_COMMAND_LINE_H_
#define GB_CLI_CLI_COMMAND_LINE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/status/statusor.h"
#include "absl/types/span.h"
#include "gb/base/validated_context.h"
#include "gb/cli/cli.h"
#include "gb/cli/cli_writer.h"

namespace gb {

namespace internal {

// A value given on the command line. A bool flag that is given is true.
using CliValue = std::variant<bool, std::string_view, int64_t, double>;

// The values given for each flag and argument, by definition, in the order
// they were given. Only a repeated flag or argument has more than one.
using CliValueMap = absl::flat_hash_map<const void*, std::vector<CliValue>>;

}  // namespace internal

//==============================================================================
// Context
//
// A command line is parsed and run with a context (see
// gb/base/validated_context.h), which holds what gb_cli and the program's
// commands need from outside it.
//==============================================================================

// The writer for a command line's help and errors. If the context has none,
// WriteCliText() is added to it. A command's run function can write its own
// errors with it too (`(*context.GetPtr<CliWriter>())(CliText::kError, ...)`),
// so that they go where gb_cli's do.
GB_CONTEXT_CONSTRAINT_DEFAULT(kConstraintCliWriter, kInOptional, CliWriter,
                              CliWriter(WriteCliText));

// The width help is wrapped to, in columns. If the context has none,
// kDefaultCliHelpWidth is added to it. A program sets its own with
// `context.SetValue<int>(kKeyCliHelpWidth, width)`.
inline constexpr const char* kKeyCliHelpWidth = "cli_help_width";
inline constexpr int kDefaultCliHelpWidth = 80;
GB_CONTEXT_CONSTRAINT_NAMED_DEFAULT(kConstraintCliHelpWidth, kInOptional, int,
                                    kKeyCliHelpWidth, kDefaultCliHelpWidth);

// A mistake on the command line that a command's run function finds, as only
// running can find some, such as two arguments naming the same file. Its
// message says what is wrong as a validator's does. A run function sets it with
// `context.SetValue<std::string>(kKeyCliUsageError, message)` and returns
// false, and gb_cli writes it as it writes the mistakes parsing finds (see
// CliCommandLine::Run()). The command fails if it is set, even if the run
// function returns true.
//
// A run function writes its other errors itself, as not every failure should
// point at the help.
inline constexpr const char* kKeyCliUsageError = "cli_usage_error";
GB_CONTEXT_CONSTRAINT_NAMED(kConstraintCliUsageError, kOutOptional, std::string,
                            kKeyCliUsageError);

// What gb_cli reads from the context a command line is parsed with, and adds to
// it.
using CliContract =
    ContextContract<kConstraintCliWriter, kConstraintCliHelpWidth,
                    kConstraintCliUsageError>;

//==============================================================================
// CliCommandLine
//==============================================================================

// A parsed command line: the command it names, and the values given for that
// command's flags and arguments and those of the commands above it. This is
// made by ParseCommandLine(), and keeps the context it was parsed with.
//
// String values point into the arguments that were parsed, so the arguments
// must outlive this.
class CliCommandLine {
 public:
  // Returns the program: the root of the command tree.
  const CliCommand* GetProgram() const { return path_.front(); }

  // Returns the command the command line names, which is the one that runs, or
  // the one help is for.
  const CliCommand* GetCommand() const { return path_.back(); }

  // Returns the path from the program to the command the command line names.
  absl::Span<const CliCommand* const> GetCommandPath() const { return path_; }

  // Runs the command with this command line, returning whether it succeeded.
  //
  // The command's run function gets the context, validated against gb_cli's
  // constraints (CliContract) and those of every command in the path. If that
  // fails, as when a required value is missing, the error is reported as
  // ValidatedContext reports any error, and this returns false without running
  // the command. If the command doesn't add a value its constraints say it
  // must, that is reported the same way, and this returns false.
  //
  // If the run function sets kConstraintCliUsageError, this writes it to the
  // context's writer as ParseCommandLine() words its errors (`prog: <message>.
  // Run "prog --help" for help.`), and returns false. Any value already in the
  // context is cleared first, so only this run's is seen.
  //
  // If the command line asks for help, with "--help", "-h", or the help command
  // (see cli_help.h), this writes the command's help (FormatCliHelp()), wrapped
  // to the context's help width, to the context's writer instead, and succeeds.
  // It does the same for a command with no run function.
  bool Run();

  // Returns whether a bool flag was given.
  //
  // The flag must belong to a command in the command path, and the command
  // line must not ask for help (CHECK).
  bool Get(const CliFlag<bool>& flag) const;

  // Returns a flag's value if it was given, else its default value, else
  // std::nullopt.
  //
  // The flag must belong to a command in the command path, must not be
  // repeated (use GetAll()), and the command line must not ask for help
  // (CHECK).
  template <typename T>
  std::optional<T> Get(const CliFlag<T>& flag) const;

  // Returns a repeated flag's values, in the order they were given, or none
  // if it wasn't given.
  //
  // The flag must belong to a command in the command path, must be repeated,
  // and the command line must not ask for help (CHECK).
  template <typename T>
  std::vector<T> GetAll(const CliFlag<T>& flag) const;

  // A bool flag can't be repeated.
  std::vector<bool> GetAll(const CliFlag<bool>& flag) const = delete;

  // Returns an argument's value if it was given, else its default value, else
  // std::nullopt. A required argument is always given.
  //
  // The argument must belong to the command that runs, must not be repeated
  // (use GetAll()), and the command line must not ask for help (CHECK).
  template <typename T>
  std::optional<T> Get(const CliArg<T>& arg) const;

  // Returns a repeated argument's values, in the order they were given, or
  // none if it wasn't given. A required repeated argument always has at least
  // one.
  //
  // The argument must belong to the command that runs, must be repeated, and
  // the command line must not ask for help (CHECK).
  template <typename T>
  std::vector<T> GetAll(const CliArg<T>& arg) const;

 private:
  friend absl::StatusOr<CliCommandLine> ParseCommandLine(
      CliContract contract, const CliCommand* program,
      absl::Span<const std::string_view> args);

  CliCommandLine(ValidatedContext context, std::vector<const CliCommand*> path,
                 internal::CliValueMap values, bool is_help)
      : context_(std::move(context)),
        path_(std::move(path)),
        values_(std::move(values)),
        is_help_(is_help) {}

  // Returns the values given for `definition`, which are empty if none were.
  // CHECKs that `definition` belongs to the command path, and that this isn't
  // help.
  absl::Span<const internal::CliValue> Find(const void* definition) const;

  // Returns whether `definition` belongs to a command in the command path.
  bool IsInPath(const void* definition) const;

  ValidatedContext context_;
  std::vector<const CliCommand*> path_;
  internal::CliValueMap values_;

  // Whether the command line asks for help. Parsing stops at "--help" or "-h",
  // so values may be missing, including required arguments.
  bool is_help_;
};

// Parses `args`, the arguments after the program's name, as a command line for
// `program`, with the context `contract` holds.
//
// This returns an InvalidArgument error if the command line isn't valid, whose
// message says what is wrong in terms ready to show the user, and ends by
// saying how to get help. `program` must be valid (see ValidateCliCommand(),
// which this CHECKs).
//
// The context is validated against CliContract, and, as each command is
// reached, against the constraints of its flags' and arguments' validators and
// those of the commands above it, which read from it. If it isn't valid, the
// error is reported as ValidatedContext reports any error, and this returns a
// FailedPrecondition error, as that is the program's mistake rather than the
// user's. It also returns a FailedPrecondition error if a validator returns
// any error other than InvalidArgument (see CliValidator::validate).
//
// A command line that is valid may ask for help rather than for the command to
// run, so pass it to CliCommandLine::Run(), which handles both, rather than
// reading its values directly.
//
// String values point into `args`, so `args` must outlive the command line. A
// context passed by pointer must outlive it too.
absl::StatusOr<CliCommandLine> ParseCommandLine(
    CliContract contract, const CliCommand* program,
    absl::Span<const std::string_view> args);

// As above, with an empty context.
absl::StatusOr<CliCommandLine> ParseCommandLine(
    const CliCommand* program, absl::Span<const std::string_view> args);

}  // namespace gb

#endif  // GB_CLI_CLI_COMMAND_LINE_H_
