// Copyright (c) 2026 John Pursey
//
// Use of this source code is governed by an MIT-style License that can be found
// in the LICENSE file or at https://opensource.org/licenses/MIT.

#include "gb/cli/cli.h"

#include <cstdint>
#include <string_view>
#include <vector>

#include "absl/status/status.h"
#include "gb/base/validated_context.h"
#include "gb/cli/cli_help.h"
#include "gtest/gtest.h"

namespace gb {
namespace {

const CliFlag<bool> kAlpha = {.name = "alpha", .short_name = 'a'};
const CliFlag<std::string_view> kValue = {.name = "value", .short_name = 'v'};
const CliArg<std::string_view> kRequired = {.name = "required"};
const CliArg<std::string_view> kOptional = {.name = "optional",
                                            .optional = true};

const CliCommand kSub = {.name = "sub", .flags = {&kValue}};
const CliCommand kOtherSub = {.name = "other", .flags = {&kValue}};
const CliCommand kValid = {
    .name = "prog",
    .flags = {&kAlpha},
    .commands = {&kSub, &kOtherSub},
};

TEST(CliCommandTest, ListsHoldTheirElements) {
  ASSERT_EQ(kValid.flags.size(), 1);
  EXPECT_EQ(kValid.flags.begin()[0], CliAnyFlag(&kAlpha));
  ASSERT_EQ(kValid.commands.size(), 2);
  EXPECT_EQ(kValid.commands.begin()[0], &kSub);
  EXPECT_EQ(kValid.commands.begin()[1], &kOtherSub);
}

TEST(ValidateCliCommandTest, Valid) {
  EXPECT_TRUE(ValidateCliCommand(&kValid).ok());
}

TEST(ValidateCliCommandTest, ValidWithArgs) {
  static const CliCommand kProgram = {
      .name = "prog",
      .flags = {&kAlpha, &kValue},
      .args = {&kRequired, &kOptional},
  };
  EXPECT_TRUE(ValidateCliCommand(&kProgram).ok());
}

TEST(ValidateCliCommandTest, NullCommand) {
  static const CliCommand kProgram = {.name = "prog", .commands = {nullptr}};
  const absl::Status status = ValidateCliCommand(&kProgram);
  EXPECT_EQ(status.code(), absl::StatusCode::kInvalidArgument);
  EXPECT_EQ(status.message(), "prog: null command");
}

TEST(ValidateCliCommandTest, NoName) {
  static const CliCommand kNoName = {};
  static const CliCommand kProgram = {.name = "prog", .commands = {&kNoName}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog : command has no name");
}

TEST(ValidateCliCommandTest, NameStartsWithDash) {
  static const CliCommand kDash = {.name = "-sub"};
  static const CliCommand kProgram = {.name = "prog", .commands = {&kDash}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog -sub: command name starts with \"-\"");
}

const CliCommand kContainsItself = {
    .name = "prog",
    .commands = {&kContainsItself},
};

TEST(ValidateCliCommandTest, ContainsItself) {
  EXPECT_EQ(ValidateCliCommand(&kContainsItself).message(),
            "prog: command \"prog\" contains itself");
}

TEST(ValidateCliCommandTest, DuplicateCommand) {
  static const CliCommand kSubAgain = {.name = "sub"};
  static const CliCommand kProgram = {.name = "prog",
                                      .commands = {&kSub, &kSubAgain}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: duplicate command \"sub\"");
}

TEST(ValidateCliCommandTest, ArgsAndCommands) {
  static const CliCommand kProgram = {
      .name = "prog",
      .args = {&kRequired},
      .commands = {&kSub},
  };
  EXPECT_TRUE(ValidateCliCommand(&kProgram).ok());
}

TEST(ValidateCliCommandTest, OptionalArgsAndCommands) {
  static const CliCommand kProgram = {
      .name = "prog",
      .args = {&kRequired, &kOptional},
      .commands = {&kSub},
  };
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: optional argument <optional> is in a command with commands");
}

TEST(ValidateCliCommandTest, NullConstraint) {
  static const CliCommand kProgram = {.name = "prog", .constraints = {nullptr}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: command has a null constraint");
}

TEST(ValidateCliCommandTest, FlagNoName) {
  static const CliFlag<bool> kNoName = {.short_name = 'n'};
  static const CliCommand kProgram = {.name = "prog", .flags = {&kNoName}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(), "prog: flag has no name");
}

TEST(ValidateCliCommandTest, FlagNameStartsWithDash) {
  static const CliFlag<bool> kDash = {.name = "-dash"};
  static const CliCommand kProgram = {.name = "prog", .flags = {&kDash}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: flag name \"-dash\" starts with \"-\" or contains \"=\"");
}

TEST(ValidateCliCommandTest, FlagNameContainsEquals) {
  static const CliFlag<std::string_view> kEquals = {.name = "a=b"};
  static const CliCommand kProgram = {.name = "prog", .flags = {&kEquals}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: flag name \"a=b\" starts with \"-\" or contains \"=\"");
}

TEST(ValidateCliCommandTest, InvalidShortName) {
  static const CliFlag<bool> kDash = {.name = "dash", .short_name = '-'};
  static const CliFlag<bool> kSpace = {.name = "space", .short_name = ' '};
  static const CliCommand kDashProgram = {.name = "prog", .flags = {&kDash}};
  static const CliCommand kSpaceProgram = {.name = "prog", .flags = {&kSpace}};
  EXPECT_EQ(ValidateCliCommand(&kDashProgram).message(),
            "prog: flag \"--dash\" has an invalid short name");
  EXPECT_EQ(ValidateCliCommand(&kSpaceProgram).message(),
            "prog: flag \"--space\" has an invalid short name");
}

TEST(ValidateCliCommandTest, ShortNameThatStartsANumber) {
  static const CliFlag<bool> kDigit = {.name = "digit", .short_name = '5'};
  static const CliFlag<bool> kDot = {.name = "dot", .short_name = '.'};
  static const CliCommand kDigitProgram = {.name = "prog", .flags = {&kDigit}};
  static const CliCommand kDotProgram = {.name = "prog", .flags = {&kDot}};
  EXPECT_EQ(ValidateCliCommand(&kDigitProgram).message(),
            "prog: flag \"--digit\" has an invalid short name");
  EXPECT_EQ(ValidateCliCommand(&kDotProgram).message(),
            "prog: flag \"--dot\" has an invalid short name");
}

TEST(ValidateCliCommandTest, FlagNamesReservedForHelp) {
  static const CliFlag<bool> kHelp = {.name = "help"};
  static const CliFlag<bool> kHeight = {.name = "height", .short_name = 'h'};
  static const CliCommand kHelpProgram = {.name = "prog", .flags = {&kHelp}};
  static const CliCommand kHeightProgram = {.name = "prog",
                                            .flags = {&kHeight}};
  EXPECT_EQ(ValidateCliCommand(&kHelpProgram).message(),
            "prog: flag \"--help\" is reserved for help");
  EXPECT_EQ(ValidateCliCommand(&kHeightProgram).message(),
            "prog: flag \"--height\" has short name \"-h\", which is reserved "
            "for help");
}

TEST(ValidateCliCommandTest, ValidWithHelpCommand) {
  static const CliCommand kProgram = {
      .name = "prog",
      .commands = {&kSub, &kCliHelpCommand},
  };
  static const CliCommand kNested = {
      .name = "prog",
      .commands = {&kProgram, &kCliHelpCommand},
  };
  EXPECT_TRUE(ValidateCliCommand(&kProgram).ok());
  EXPECT_TRUE(ValidateCliCommand(&kNested).ok());
}

absl::Status ValidateAnything(const ValidatedContext&, const bool&) {
  return absl::OkStatus();
}

const CliValidator<bool> kAnything = {.validate = ValidateAnything};

TEST(ValidateCliCommandTest, BoolFlagWithValueFields) {
  static const CliFlag<bool> kValueName = {.name = "a", .value_name = "x"};
  static const CliFlag<bool> kDefault = {.name = "b", .default_value = true};
  static const CliFlag<bool> kValidators = {.name = "c",
                                            .validators = {&kAnything}};
  static const CliCommand kValueNameProgram = {.name = "prog",
                                               .flags = {&kValueName}};
  static const CliCommand kDefaultProgram = {.name = "prog",
                                             .flags = {&kDefault}};
  static const CliCommand kValidatorsProgram = {.name = "prog",
                                                .flags = {&kValidators}};
  EXPECT_EQ(ValidateCliCommand(&kValueNameProgram).message(),
            "prog: flag \"--a\" is a bool, so can't have a value name");
  EXPECT_EQ(ValidateCliCommand(&kDefaultProgram).message(),
            "prog: flag \"--b\" is a bool, so can't have a default value");
  EXPECT_EQ(ValidateCliCommand(&kValidatorsProgram).message(),
            "prog: flag \"--c\" is a bool, so can't have validators");
}

TEST(ValidateCliCommandTest, ValidRequiredFlag) {
  static const CliFlag<std::string_view> kRequiredFlag = {.name = "a",
                                                          .optional = false};
  static const CliCommand kProgram = {.name = "prog",
                                      .flags = {&kRequiredFlag}};
  EXPECT_TRUE(ValidateCliCommand(&kProgram).ok());
}

TEST(ValidateCliCommandTest, RequiredBoolFlag) {
  static const CliFlag<bool> kRequiredFlag = {.name = "a", .optional = false};
  static const CliCommand kProgram = {.name = "prog",
                                      .flags = {&kRequiredFlag}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: flag \"--a\" is a bool, so can't be required");
}

TEST(ValidateCliCommandTest, RequiredFlagWithDefault) {
  static const CliFlag<int64_t> kRequiredFlag = {
      .name = "a",
      .optional = false,
      .default_value = 1,
  };
  static const CliCommand kProgram = {.name = "prog",
                                      .flags = {&kRequiredFlag}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: flag \"--a\" is required, so can't have a default value");
}

TEST(ValidateCliCommandTest, ValidRepeatedFlags) {
  static const CliFlag<std::string_view> kOptional = {.name = "a",
                                                      .repeated = true};
  static const CliFlag<int64_t> kRequired = {
      .name = "b",
      .optional = false,
      .repeated = true,
  };
  static const CliCommand kProgram = {.name = "prog",
                                      .flags = {&kOptional, &kRequired}};
  EXPECT_TRUE(ValidateCliCommand(&kProgram).ok());
}

TEST(ValidateCliCommandTest, RepeatedBoolFlag) {
  static const CliFlag<bool> kRepeatedFlag = {.name = "a", .repeated = true};
  static const CliCommand kProgram = {.name = "prog",
                                      .flags = {&kRepeatedFlag}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: flag \"--a\" is a bool, so can't be repeated");
}

TEST(ValidateCliCommandTest, RepeatedFlagWithDefault) {
  static const CliFlag<double> kRepeatedFlag = {
      .name = "a",
      .repeated = true,
      .default_value = 1.0,
  };
  static const CliCommand kProgram = {.name = "prog",
                                      .flags = {&kRepeatedFlag}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: flag \"--a\" is repeated, so can't have a default value");
}

TEST(ValidateCliCommandTest, ValidChoices) {
  static const CliFlag<std::string_view> kFlag = {
      .name = "color",
      .choices = {{.name = "red"}, {.name = "green"}},
  };
  static const CliArg<std::string_view> kArg = {
      .name = "color",
      .choices = {{.name = "red"}},
  };
  static const CliCommand kProgram = {
      .name = "prog",
      .flags = {&kFlag},
      .args = {&kArg},
  };
  EXPECT_TRUE(ValidateCliCommand(&kProgram).ok());
}

TEST(ValidateCliCommandTest, ChoicesOnAnotherType) {
  static const CliFlag<bool> kBool = {.name = "a", .choices = {{.name = "x"}}};
  static const CliArg<int64_t> kInteger = {.name = "b",
                                           .choices = {{.name = "1"}}};
  static const CliCommand kBoolProgram = {.name = "prog", .flags = {&kBool}};
  static const CliCommand kIntegerProgram = {.name = "prog",
                                             .args = {&kInteger}};
  EXPECT_EQ(ValidateCliCommand(&kBoolProgram).message(),
            "prog: flag \"--a\" isn't a string, so can't have choices");
  EXPECT_EQ(ValidateCliCommand(&kIntegerProgram).message(),
            "prog: argument <b> isn't a string, so can't have choices");
}

TEST(ValidateCliCommandTest, EmptyChoice) {
  static const CliFlag<std::string_view> kFlag = {
      .name = "color",
      .choices = {{.name = "red"}, {.name = ""}},
  };
  static const CliCommand kProgram = {.name = "prog", .flags = {&kFlag}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: flag \"--color\" has an empty choice");
}

TEST(ValidateCliCommandTest, ChoiceStartsWithDash) {
  static const CliArg<std::string_view> kArg = {
      .name = "color",
      .choices = {{.name = "-red"}},
  };
  static const CliCommand kProgram = {.name = "prog", .args = {&kArg}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: argument <color> has choice \"-red\", which starts with "
            "\"-\"");
}

TEST(ValidateCliCommandTest, DuplicateChoice) {
  static const CliArg<std::string_view> kArg = {
      .name = "color",
      .choices = {{.name = "red"}, {.name = "red"}},
  };
  static const CliCommand kProgram = {.name = "prog", .args = {&kArg}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: argument <color> has duplicate choice \"red\"");
}

GB_CONTEXT_CONSTRAINT(kConstraintIn, kInRequired, int);
GB_CONTEXT_CONSTRAINT(kConstraintOut, kOutOptional, int);

absl::Status ValidateAnyNumber(const ValidatedContext&, const int64_t&) {
  return absl::OkStatus();
}

const CliValidator<int64_t> kAnyNumber = {.validate = ValidateAnyNumber};
const CliValidator<int64_t> kAnyNumberWithInput = {
    .validate = ValidateAnyNumber,
    .constraints = {&kConstraintIn},
};

TEST(ValidateCliCommandTest, ValidValidators) {
  static const CliFlag<int64_t> kFlag = {
      .name = "a",
      .validators = {&kAnyNumber, &kAnyNumberWithInput},
  };
  static const CliArg<int64_t> kArg = {
      .name = "b",
      .validators = {&kAnyNumberWithInput},
  };
  static const CliCommand kProgram = {
      .name = "prog",
      .flags = {&kFlag},
      .args = {&kArg},
  };
  EXPECT_TRUE(ValidateCliCommand(&kProgram).ok());
}

TEST(ValidateCliCommandTest, NullValidator) {
  static const CliFlag<int64_t> kFlag = {.name = "a", .validators = {nullptr}};
  static const CliCommand kProgram = {.name = "prog", .flags = {&kFlag}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: flag \"--a\" has a null validator");
}

TEST(ValidateCliCommandTest, ValidatorWithNoFunction) {
  static const CliValidator<int64_t> kNoFunction = {};
  static const CliFlag<int64_t> kFlag = {.name = "a",
                                         .validators = {&kNoFunction}};
  static const CliArg<int64_t> kArg = {.name = "b",
                                       .validators = {&kNoFunction}};
  static const CliCommand kFlagProgram = {.name = "prog", .flags = {&kFlag}};
  static const CliCommand kArgProgram = {.name = "prog", .args = {&kArg}};
  EXPECT_EQ(ValidateCliCommand(&kFlagProgram).message(),
            "prog: flag \"--a\" has a validator with no function");
  EXPECT_EQ(ValidateCliCommand(&kArgProgram).message(),
            "prog: argument <b> has a validator with no function");
}

TEST(ValidateCliCommandTest, ValidatorWithNullConstraint) {
  static const CliValidator<int64_t> kNullConstraint = {
      .validate = ValidateAnyNumber,
      .constraints = {nullptr},
  };
  static const CliFlag<int64_t> kFlag = {.name = "a",
                                         .validators = {&kNullConstraint}};
  static const CliCommand kProgram = {.name = "prog", .flags = {&kFlag}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: flag \"--a\" has a validator with a null constraint");
}

TEST(ValidateCliCommandTest, ValidatorWithOutputConstraint) {
  static const CliValidator<int64_t> kOutput = {
      .validate = ValidateAnyNumber,
      .constraints = {&kConstraintIn, &kConstraintOut},
  };
  static const CliArg<int64_t> kArg = {.name = "b", .validators = {&kOutput}};
  static const CliCommand kProgram = {.name = "prog", .args = {&kArg}};
  EXPECT_EQ(
      ValidateCliCommand(&kProgram).message(),
      "prog: argument <b> has a validator with a constraint that isn't an "
      "input");
}

TEST(ValidateCliCommandTest, DuplicateFlag) {
  static const CliFlag<std::string_view> kAlphaValue = {.name = "alpha"};
  static const CliCommand kProgram = {.name = "prog",
                                      .flags = {&kAlpha, &kAlphaValue}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: duplicate flag \"--alpha\"");
}

TEST(ValidateCliCommandTest, SameFlagTwice) {
  static const CliCommand kProgram = {.name = "prog",
                                      .flags = {&kAlpha, &kAlpha}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: duplicate flag \"--alpha\"");
}

TEST(ValidateCliCommandTest, DuplicateShortName) {
  static const CliFlag<bool> kOther = {.name = "other", .short_name = 'a'};
  static const CliCommand kProgram = {.name = "prog",
                                      .flags = {&kAlpha, &kOther}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: duplicate flag \"-a\"");
}

TEST(ValidateCliCommandTest, DuplicateFlagFromParent) {
  static const CliCommand kAlphaSub = {.name = "sub", .flags = {&kAlpha}};
  static const CliCommand kProgram = {
      .name = "prog",
      .flags = {&kAlpha},
      .commands = {&kAlphaSub},
  };
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog sub: duplicate flag \"--alpha\"");
}

TEST(ValidateCliCommandTest, DuplicateShortNameFromParent) {
  static const CliFlag<bool> kOther = {.name = "other", .short_name = 'a'};
  static const CliCommand kOtherSub = {.name = "sub", .flags = {&kOther}};
  static const CliCommand kProgram = {
      .name = "prog",
      .flags = {&kAlpha},
      .commands = {&kOtherSub},
  };
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog sub: duplicate flag \"-a\"");
}

TEST(ValidateCliCommandTest, ArgNoName) {
  static const CliArg<std::string_view> kNoName = {};
  static const CliCommand kProgram = {.name = "prog", .args = {&kNoName}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: argument has no name");
}

TEST(ValidateCliCommandTest, DuplicateArg) {
  static const CliArg<std::string_view> kRequiredAgain = {.name = "required"};
  static const CliCommand kProgram = {.name = "prog",
                                      .args = {&kRequired, &kRequiredAgain}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: duplicate argument <required>");
}

TEST(ValidateCliCommandTest, RequiredAfterOptional) {
  static const CliCommand kProgram = {.name = "prog",
                                      .args = {&kOptional, &kRequired}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: required argument <required> follows an optional one");
}

TEST(ValidateCliCommandTest, ValidRepeatedArgs) {
  static const CliArg<std::string_view> kRequiredFiles = {.name = "file",
                                                          .repeated = true};
  static const CliArg<double> kOptionalSizes = {
      .name = "size",
      .optional = true,
      .repeated = true,
  };
  static const CliCommand kRequiredProgram = {
      .name = "prog",
      .args = {&kRequired, &kRequiredFiles},
  };
  static const CliCommand kOptionalProgram = {
      .name = "prog",
      .args = {&kRequired, &kOptional, &kOptionalSizes},
  };
  EXPECT_TRUE(ValidateCliCommand(&kRequiredProgram).ok());
  EXPECT_TRUE(ValidateCliCommand(&kOptionalProgram).ok());
}

TEST(ValidateCliCommandTest, RepeatedArgWithDefault) {
  static const CliArg<int64_t> kRepeatedArg = {
      .name = "a",
      .optional = true,
      .repeated = true,
      .default_value = 1,
  };
  static const CliCommand kProgram = {.name = "prog", .args = {&kRepeatedArg}};
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: argument <a> is repeated, so can't have a default value");
}

TEST(ValidateCliCommandTest, ArgAfterRepeated) {
  static const CliArg<std::string_view> kRepeatedArg = {.name = "file",
                                                        .repeated = true};
  static const CliCommand kRequiredProgram = {
      .name = "prog",
      .args = {&kRepeatedArg, &kRequired},
  };
  static const CliCommand kOptionalProgram = {
      .name = "prog",
      .args = {&kRepeatedArg, &kOptional},
  };
  EXPECT_EQ(ValidateCliCommand(&kRequiredProgram).message(),
            "prog: argument <required> follows a repeated one");
  EXPECT_EQ(ValidateCliCommand(&kOptionalProgram).message(),
            "prog: argument <optional> follows a repeated one");
}

TEST(ValidateCliCommandTest, RepeatedArgAndCommands) {
  static const CliArg<std::string_view> kRepeatedArg = {.name = "file",
                                                        .repeated = true};
  static const CliCommand kProgram = {
      .name = "prog",
      .args = {&kRepeatedArg},
      .commands = {&kSub},
  };
  EXPECT_EQ(ValidateCliCommand(&kProgram).message(),
            "prog: repeated argument <file> is in a command with commands");
}

//==============================================================================
// Added flags and commands
//
// These commands are made at run time, as added flags and commands are for.
//==============================================================================

TEST(ValidateCliCommandTest, ValidWithAddedFlagsAndCommands) {
  static const CliFlag<bool> kBeta = {.name = "beta", .short_name = 'b'};
  const std::vector<CliAnyFlag> flags = {&kBeta};
  const std::vector<const CliCommand*> commands = {&kOtherSub};
  const CliCommand program = {
      .name = "prog",
      .flags = {&kAlpha},
      .added_flags = flags,
      .commands = {&kSub},
      .added_commands = commands,
  };
  EXPECT_TRUE(ValidateCliCommand(&program).ok());
}

TEST(ValidateCliCommandTest, InvalidAddedFlag) {
  static const CliFlag<bool> kNoName = {};
  const std::vector<CliAnyFlag> flags = {&kNoName};
  const CliCommand program = {.name = "prog", .added_flags = flags};
  EXPECT_EQ(ValidateCliCommand(&program).message(), "prog: flag has no name");
}

TEST(ValidateCliCommandTest, DuplicateAddedFlag) {
  static const CliFlag<std::string_view> kAlphaValue = {.name = "alpha"};
  const std::vector<CliAnyFlag> flags = {&kAlphaValue};
  const CliCommand program = {
      .name = "prog",
      .flags = {&kAlpha},
      .added_flags = flags,
  };
  EXPECT_EQ(ValidateCliCommand(&program).message(),
            "prog: duplicate flag \"--alpha\"");
}

TEST(ValidateCliCommandTest, DuplicateShortNameFromParentAddedFlag) {
  static const CliFlag<bool> kOther = {.name = "other", .short_name = 'a'};
  static const CliCommand kShortSub = {.name = "sub", .flags = {&kOther}};
  const std::vector<CliAnyFlag> flags = {&kAlpha};
  const CliCommand program = {
      .name = "prog",
      .added_flags = flags,
      .commands = {&kShortSub},
  };
  EXPECT_EQ(ValidateCliCommand(&program).message(),
            "prog sub: duplicate flag \"-a\"");
}

TEST(ValidateCliCommandTest, InvalidAddedCommand) {
  static const CliCommand kDash = {.name = "-sub"};
  const std::vector<const CliCommand*> commands = {&kDash};
  const CliCommand program = {.name = "prog", .added_commands = commands};
  EXPECT_EQ(ValidateCliCommand(&program).message(),
            "prog -sub: command name starts with \"-\"");
}

TEST(ValidateCliCommandTest, DuplicateAddedCommand) {
  static const CliCommand kSubAgain = {.name = "sub"};
  const std::vector<const CliCommand*> commands = {&kSubAgain};
  const CliCommand program = {
      .name = "prog",
      .commands = {&kSub},
      .added_commands = commands,
  };
  EXPECT_EQ(ValidateCliCommand(&program).message(),
            "prog: duplicate command \"sub\"");
}

TEST(ValidateCliCommandTest, OptionalArgsAndAddedCommands) {
  const std::vector<const CliCommand*> commands = {&kSub};
  const CliCommand program = {
      .name = "prog",
      .args = {&kOptional},
      .added_commands = commands,
  };
  EXPECT_EQ(ValidateCliCommand(&program).message(),
            "prog: optional argument <optional> is in a command with commands");
}

}  // namespace
}  // namespace gb
