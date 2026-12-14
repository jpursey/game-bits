// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#ifndef GB_CLI_CLI_H_
#define GB_CLI_CLI_H_

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <type_traits>
#include <variant>

#include "absl/status/status.h"
#include "absl/types/span.h"
#include "gb/base/validated_context.h"

namespace gb {

//==============================================================================
// Command line definitions
//
// A program's command line is defined as constant data: a tree of commands,
// rooted at the program itself, each with its own flags, positional arguments,
// and subcommands. For example:
//
//   const gb::CliFlag<std::string_view> kOutput = {
//       .name = "output",
//       .short_name = 'o',
//       .value_name = "file",
//       .help = "Where to write the result.",
//   };
//   const gb::CliFlag<bool> kVerbose = {
//       .name = "verbose",
//       .help = "Writes what it does as it does it.",
//   };
//   const gb::CliArg<std::string_view> kInput = {
//       .name = "input file",
//       .help = "The file to read.",
//   };
//
//   bool Run(gb::ValidatedContext& context,
//            const gb::CliCommandLine& command_line);
//
//   const gb::CliCommand kProgram = {
//       .name = "convert",
//       .help = "Converts a file.",
//       .flags = {&kOutput, &kVerbose},
//       .args = {&kInput},
//       .run = Run,
//   };
//
// The command that runs reads the values given for them from the parsed
// CliCommandLine (see cli_command_line.h), using the same definitions.
//
// A flag's or argument's value is a std::string_view, int64_t, or double, and a
// flag may also be a bool.
//
// Definitions must be `const` with static storage: at namespace scope, or
// `static` within a function. Their lists are initializer lists (CliFlags,
// CliCommands, and so on), which point into constant data, so a definition that
// is a temporary or a local, or a copy of one, is left pointing at nothing once
// it goes out of scope. A list may also be defined on its own, with static
// storage, and shared by definitions: `const gb::CliFlags kCoreFlags = {...};`.
//
// A command made at run time, from parts of the program that each have their
// own flags or subcommands, gives them in its `added_flags` and
// `added_commands` instead (see CliCommand). Its other lists may be braced
// lists if it is a local, which keeps their arrays as long as it is in scope,
// or copies of lists with static storage, such as `kCoreFlags`. A braced list
// written where a class member is initialized is destroyed when the
// constructor returns, so a command that is a class member uses only the
// latter.
//
// Definitions with lists can't be constexpr (see internal::CliNotConstexpr), so
// they are initialized when the program starts, not at compile time. A
// definition may refer to others by address, but must not be read before
// main() starts.
//==============================================================================

class CliCommandLine;

namespace internal {

// A member that makes a definition with lists fail to compile as constexpr.
// MSVC miscompiles a constexpr aggregate with an initializer list member: the
// list's elements are left zero at run time. The same definition as `const` is
// correct, but is initialized dynamically, at startup.
struct CliNotConstexpr {
  // Not constexpr, and not defaulted, so a definition holding this can't be
  // constexpr.
  CliNotConstexpr() {}
};

}  // namespace internal

// The context constraints a validator or command lists.
using CliConstraints = std::initializer_list<const ContextConstraint*>;

// Validates a flag's or argument's value. This is a definition, which a flag or
// argument lists by address, as a command lists its flags. Common ones are in
// cli_validators.h. For example:
//
//   const gb::CliValidator<int64_t> kAtMostLevel = {
//       .validate = ValidateAtMostLevel,
//       .constraints = {&kConstraintSettings},
//   };
//   const gb::CliFlag<int64_t> kDepth = {
//       .name = "depth",
//       .validators = {&kAtMostLevel, &gb::kCliAtLeast<int64_t, 0>},
//   };
template <typename T>
struct CliValidator {
  // Returns an error saying what is wrong with `value`, or OK if it is
  // acceptable. This must not be null.
  //
  // An InvalidArgument error is the user's mistake, and any other is the
  // program's, such as a context value that names something the context
  // doesn't have (see ParseCommandLine()).
  //
  // `context` is the context the command line is parsed with, validated
  // against `constraints` alone, so it reads only what they name, even if
  // another validator declares more.
  absl::Status (*validate)(const ValidatedContext& context, const T& value);

  // What `validate` reads from the context. These must be inputs (kInRequired
  // or kInOptional), and point to constants, as the GB_CONTEXT_CONSTRAINT
  // macros define. Parsing fails if the context doesn't meet them, once a
  // command with a flag or argument using this validator is reached.
  CliConstraints constraints;

  // Leave unset. This is here only to prevent the definition from being
  // constexpr.
  internal::CliNotConstexpr not_constexpr;
};

// The validators a flag or argument lists.
template <typename T>
using CliValidators = std::initializer_list<const CliValidator<T>*>;

// One value a string flag or argument accepts, when it lists its choices.
struct CliChoice {
  // The value, as given on the command line. This must not be empty or start
  // with "-".
  std::string_view name;

  // Help for the value.
  std::string_view help;
};

// The choices a string flag or argument lists.
using CliChoices = std::initializer_list<CliChoice>;

// A flag: `--name value`, `--name=value`, or `-n value`.
//
// A CliFlag<bool> takes no value: it is given as `--name` or `-n`, which makes
// it true, and is otherwise false. It must leave `value_name`, `optional`,
// `repeated`, `choices`, `default_value`, and `validators` unset.
template <typename T>
struct CliFlag {
  static_assert(std::is_same_v<T, bool> ||
                    std::is_same_v<T, std::string_view> ||
                    std::is_same_v<T, int64_t> || std::is_same_v<T, double>,
                "A flag's value is a bool, std::string_view, int64_t, or "
                "double");

  // The flag's long name, without the leading "--". This must not be empty,
  // start with "-", or contain "=", and must not be "help", which every
  // command has.
  std::string_view name;

  // The flag's short name, without the leading "-", or 0 if it has none. This
  // must be a visible ASCII character other than "-", ".", or a digit, as a
  // word starting with "-" then a digit or "." is a negative number, and must
  // not be "h", which every command has for help.
  char short_name = 0;

  // What the flag's value is, as shown in help: "--output <file>". If this is
  // empty, the flag's name is used instead.
  std::string_view value_name;

  // Help for the flag.
  std::string_view help;

  // Whether the flag may be left out. Parsing fails if a required flag
  // (`.optional = false`) of a command in the path isn't given, unless help is
  // asked for. A required flag can't have a default value.
  bool optional = true;

  // Whether the flag may be given any number of times, once for each value,
  // as a list (`-D A=1 -D B=2`). Each value is validated on its own. A
  // repeated flag's values are read with CliCommandLine::GetAll(), not Get().
  // A required repeated flag must be given at least once. A repeated flag
  // can't have a default value, as it has no values if it isn't given.
  bool repeated = false;

  // The values a string flag accepts, if it only accepts some. Each must be
  // unique. Only a string flag can have choices.
  CliChoices choices;

  // The value if the flag isn't given, if any. This is not validated.
  std::optional<T> default_value;

  // Validators for the value, run in order until one fails.
  CliValidators<T> validators;

  // Leave unset. This is here only to prevent the definition from being
  // constexpr.
  internal::CliNotConstexpr not_constexpr;
};

// A positional argument.
template <typename T>
struct CliArg {
  static_assert(std::is_same_v<T, std::string_view> ||
                    std::is_same_v<T, int64_t> || std::is_same_v<T, double>,
                "An argument's value is a std::string_view, int64_t, or "
                "double (use a CliFlag<bool> for a bool)");

  // The argument's name, as shown in help and errors: "<input file>". This
  // must not be empty.
  std::string_view name;

  // Help for the argument.
  std::string_view help;

  // Whether the argument may be left out. Optional arguments must follow all
  // required ones in a command, and a command with subcommands can't have
  // them.
  bool optional = false;

  // Whether the argument takes every word left after the arguments before it,
  // as a list (`<file>...`), such as the files a shell expands a pattern to.
  // Only a command's last argument can be repeated, and a command with
  // subcommands can't have one. Each value is validated on its own. A repeated
  // argument's values are read with CliCommandLine::GetAll(), not Get(). A
  // required repeated argument must be given at least once. A repeated
  // argument can't have a default value, as it has no values if it isn't
  // given.
  bool repeated = false;

  // The values a string argument accepts, if it only accepts some. Each must
  // be unique. Only a string argument can have choices.
  CliChoices choices;

  // The value if the argument isn't given, if any. Only an optional argument
  // can be left out, so a required argument's default is never used. This is
  // not validated.
  std::optional<T> default_value;

  // Validators for the value, run in order until one fails.
  CliValidators<T> validators;

  // Leave unset. This is here only to prevent the definition from being
  // constexpr.
  internal::CliNotConstexpr not_constexpr;
};

// A flag of any value type, as a command lists it: `{&kOutput, &kVerbose}`.
using CliAnyFlag =
    std::variant<const CliFlag<bool>*, const CliFlag<std::string_view>*,
                 const CliFlag<int64_t>*, const CliFlag<double>*>;

// A positional argument of any value type, as a command lists it:
// `{&kInput, &kCount}`.
using CliAnyArg = std::variant<const CliArg<std::string_view>*,
                               const CliArg<int64_t>*, const CliArg<double>*>;

// The flags a command lists.
using CliFlags = std::initializer_list<CliAnyFlag>;

// The positional arguments a command lists.
using CliArgs = std::initializer_list<CliAnyArg>;

// The subcommands a command lists.
struct CliCommand;
using CliCommands = std::initializer_list<const CliCommand*>;

// A command: the program itself, or one of its subcommands, named by a bare
// word on the command line (`program build`).
//
// A command with subcommands may also have positional arguments, which are
// given before the subcommand's name (`program <image> format`). They must all
// be required, so the parser always takes exactly that many words before
// looking for a subcommand, and an argument is never taken for a subcommand's
// name. The help command (see cli_help.h) is a subcommand too, so it also
// follows them.
//
// A command's flags are accepted anywhere after its name, including after its
// subcommands' names. Every command also takes "--help" and "-h", which ask for
// its help (see CliCommandLine::Run()).
struct CliCommand {
  // The command's name. For the program, this is the name used in help and
  // errors (rather than `argv[0]`). This must not be empty or start with "-".
  std::string_view name;

  // Help for the command.
  std::string_view help;

  // The command's flags. Their names must be unique among this command's flags
  // and those of the commands above it.
  CliFlags flags;

  // More flags, given when the command is made at run time, such as those of
  // a part of the program the command combines with others. They are treated
  // as if they followed `flags`. The caller keeps their array alive as long as
  // the command, as a span doesn't extend its life as an initializer list
  // does. The flags themselves are definitions with static storage, as any
  // others. A class holding both a command and the arrays it spans must not be
  // copied or moved, as the copy's spans would still point into the original.
  absl::Span<const CliAnyFlag> added_flags;

  // The command's positional arguments, in order. If the command has
  // subcommands, these are given before the subcommand's name.
  CliArgs args;

  // The command's subcommands.
  CliCommands commands;

  // More subcommands, given when the command is made at run time, treated as
  // if they followed `commands`. The caller keeps their array alive as long as
  // the command, as with `added_flags`.
  absl::Span<const CliCommand* const> added_commands;

  // The values the command's run function needs from the context, and those it
  // adds (see ContextConstraint). Those of the commands above it apply too.
  // These point to constants, as the GB_CONTEXT_CONSTRAINT macros define:
  // `{&kConstraintFileSystem}`.
  CliConstraints constraints;

  // Runs the command with the values given on the command line, returning
  // whether it succeeded. `context` is the context the command line was parsed
  // with, validated against gb_cli's constraints (CliContract) and those of
  // every command in the path.
  //
  // A mistake on the command line that only running finds is set as
  // kConstraintCliUsageError (see cli_command_line.h), which gb_cli writes. The
  // run function writes any other error itself.
  //
  // A command with no run function writes its help instead (see
  // CliCommandLine::Run()), so one with subcommands but no run function writes
  // its help if none of them is named.
  bool (*run)(ValidatedContext& context,
              const CliCommandLine& command_line) = nullptr;

  // Leave unset. This is here only to prevent the definition from being
  // constexpr.
  internal::CliNotConstexpr not_constexpr;
};

// Validates that `program` can be parsed unambiguously, returning an error
// describing the first problem found if it can't. ParseCommandLine() CHECKs
// this, as a definition that fails it is a programming error.
absl::Status ValidateCliCommand(const CliCommand* program);

}  // namespace gb

#endif  // GB_CLI_CLI_H_
