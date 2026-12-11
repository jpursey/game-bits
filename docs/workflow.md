# Workflow

How work is done in every project built on Game Bits, including Game Bits
itself. Each project's CLAUDE.md imports this file and adds what is specific to
the project: its commands, its libraries and their dependency order, the checks
every change gets, and its own conventions.

This file is shared, so it only says what holds in every project. Improve it
from whichever project shows the need (see [Game Bits](#game-bits)).

## Working with the user

- Every change reaches `main` as a GitHub pull request (PR) that the user
  reviews and approves, and that is squash merged (see
  [Pull requests](#pull-requests)). Where the session works depends on where it
  runs: see [Local sessions](#local-sessions) and
  [Cloud sessions](#cloud-sessions).
- Before handing a significant change (real code, not a one-line tweak or a doc
  edit) to the user, run `/simplify` and apply its fixes, then run
  `/code-review` at `medium`, and report what each found.
- A finding from either review isn't set aside because its fix belongs in
  another library or CL, or because the change is already big. Where the fix
  doesn't belong in this change, it is a CL of its own that this one waits for.
  A finding that is set aside is reported with the reason, so the user (or the
  primary session, for a child session) decides, not the session that wrote the
  code.
- Don't add new dependencies without asking.
- Don't reformat files you aren't otherwise changing.

### Names

- Offer concise, plain words: two or three candidates, the existing terms each
  one avoids colliding with, and a recommendation. No jargon, abbreviations
  known only within a narrow domain, or catch-alls ("building block",
  "manager", "helper"). Abbreviations known throughout computing, such as "OS"
  or "HTTP", are fine.
- "Add" creates something that the owner registers and keeps (`AddChild()`).
  "Create" is for factories that return a `unique_ptr` to the caller.
- "Validate" names code that judges whether something is acceptable and fails
  if it isn't (`ValidateChunk()`, "this validates that ..."), not "Check",
  which only says something is looked at. Existing "Check" names change when
  their code is otherwise changed.
- A private helper behind a public function of the same meaning takes a `Do`
  prefix (`DoAddChild()` behind `AddChild()`), or an `Impl` suffix for a type.
- Don't add symmetric APIs nothing needs, such as a `Remove` no caller uses.

## Feature workflow

A feature is designed first, then built and reviewed as a series of small
changes (CLs):
- Break the feature into CLs that are each limited to one library where
  possible, built in the project's dependency order.
- Track the plan in `docs/worklog/<feature>.md`, starting from a copy of
  `docs/worklog/template.md`: a design summary, then each CL with its
  dependencies, a status (`[ ]` not started, `[~]` in progress, `[x]`
  submitted), and **Verify** steps. The steps are the checks every change gets
  (see the project's CLAUDE.md), plus feature-specific tests and any
  performance measurements.
- The first edit for a CL flips its status to `[~]`, and it becomes `[x]` in the
  CL's own PR.
- After writing each CL, self-review it before handing it to the user. Check
  that it is correct, clean, simple, and not wasteful, and look for brittle
  design: ask "what does a caller have to remember to get this right?" (paired
  Add/Remove or Register/Unregister calls, state that must be manually kept in
  sync, ordering assumptions). Prefer designs that enforce it, such as RAII
  handles, private internals, and types that make misuse impossible, and call
  out any remaining brittleness.
- The self-review also asks what the code costs each time it runs. Code that
  runs every frame, or once for each of many items, does no work when nothing
  changed: it reads a change count from what it watches, rather than copying
  and comparing what it last saw. The hand-off says what such code costs.
- Build and check the CL, then open its PR, which the user reviews (and tests,
  where the project needs testing by hand), and approves.
- Each CL is built in a child session of its own (see
  [Child sessions](#child-sessions)), unless it is small enough that the
  primary session does it itself.
- The feature is complete when the user says so, not when the last planned CL
  lands. Only then, replace the per-CL plan with a summary of the final
  implementation (behavior, structure, and reusable building blocks), so the
  doc stays a useful reference. Move anything left undone (ideas set aside,
  known limitations worth fixing, follow-ups the user asked for) into the
  backlog as part of the same change, rather than into the summary.

Work that comes down to one or two simple CLs doesn't follow this workflow. It
is done as an ordinary PR, without a worklog plan.

### Child sessions

A feature's CLs are built by child sessions, one per CL, which the session that
designed the feature (the primary session) starts and coordinates. Each child's
context holds only its own CL, and the primary's holds the plan and what each
child reports, rather than every CL's code:
1. The primary session designs the feature with the user, and opens the plan as
   a PR of its own. Nothing is built until it merges.
2. The primary session starts a child session for each CL whose dependencies
   have merged, several at once where they don't depend on each other, in the
   order it sees fit. A CL whose dependency is still in review waits for it to
   merge, rather than being stacked in another session.
3. The child builds its CL as any CL is built: on its own branch from
   `origin/main`, checked, self-reviewed, through `/simplify` and
   `/code-review`, and opened as a PR with its verification comment and CI
   started (see [Pull requests](#pull-requests)). It doesn't subscribe to the
   PR, and it never merges.
4. The child reports to the primary session: the PR's link and branch, a short
   summary, every decision the plan didn't settle or where it departed from the
   plan and why, what each review found and what it did about it, how it was
   verified, and any open questions.
5. The primary session subscribes to the PR, so review comments, CI results,
   and the merge reach it rather than the child (GitHub sends a PR's events to
   one session), and it stays in the loop on everything asked of the PR. It
   reviews the PR against the plan, from the report and the diff: whether the
   child's decisions hold, whether the change fits the CLs merged or in review
   beside it, and what later CLs need from it. It sends revisions back to the
   child (changes from its review, a rebase onto a CL that merged ahead, or a
   fix for CI), which answers them with new commits and reports again. Once
   satisfied, it tells the user, with the PR's link and the decisions worth
   their eye.
6. The user reviews the PR as usual. The primary session passes each round of
   their comments to the child, with its own view of them where it has one.
   The child makes the changes, answers and resolves the threads, and reports
   back, and the primary session tells the user when the round is done.
7. The user approves the PR with an LGTM (see [Pull requests](#pull-requests)).
8. The primary session squash merges the PR once it is approved, as
   [Pull requests](#pull-requests) says. The user doesn't merge these PRs
   themselves, since the primary session may still be revising or ordering
   them, and a merge it didn't expect can leave later CLs built on the wrong
   base.
9. After a merge, the primary session deletes the PR's branch, has each child
   whose PR now conflicts rebase onto `main`, starts the CLs the merge
   unblocked, and ends the child's session.

A child's prompt stands on its own: the project, the feature's plan and the CL
in it, the flow above from the child's side, what it must never do (merge, push
to `main`, or start another CL), and how to reach the primary session: its
session ID in a cloud session, or its name and reference in a local one (see
[Parallel sessions](#parallel-sessions)). The feature is complete when the user
says so, and the primary session writes its summary.

The primary session chooses each child's model when it starts it, and names it
rather than leaving the child to inherit its own. It is never above the latest
Opus: the latest Opus for most CLs, or Sonnet for a CL that is purely mechanical
or very simple, such as moving files, a rename, or a simple refactor.

### Status page

With several CLs in flight at once, the user follows the feature on a status
page that the primary session keeps: a private artifact, published with the
Artifact tool once the first children start, whose link it gives the user. Its
layout is fixed, and the same for every feature. It shows, at a glance:
- **The title**, which is the feature's name and nothing more, with a count of
  the CLs in each state: merged, needs the user, in progress, and not started.
- **A strip** of the CLs that aren't merged, each colored by its state.
- **Your move:** what needs the user now, each with its link: a PR to review
  (such as a backlog item in another project), or a decision to make. A PR is
  there only once it is ready for them: reviewed by the primary session, with
  CI green and no conflict.
- **Waiting on**, and **next**: what the primary session is blocked on, and what
  it does next.
- **PRs:** every PR the feature opened, and where each stands.

The page shows one document from the artifact's own database, live, so the
primary session updates the status by writing that document rather than
publishing the page again. It updates it whenever anything changes (a child's
report, a review, a CI result, a merge, or a decision), before it tells the
user. The session's messages say what changed, and the page says where
everything stands. Where the session can't publish an artifact, it keeps the
same sections in a Markdown file the user can open instead.

Game Bits' `feature-status` skill has the page, the document it shows, and the
rules for keeping it right. The primary session loads it before it publishes
the page, and follows it at every update.

## Backlog

`docs/backlog.md` is the one home for work that isn't being done yet, so ideas
don't scatter across the worklogs. It is a flat list in rough stack rank order,
each item a heading with **Layers**, **Size**, **Feature workflow**, **Depends
on**, and **Background** fields, then a short description. Worklog docs have no
"Future ideas" section of their own.
- Anything noticed that is worth doing but out of scope belongs there, rather
  than in a comment or a worklog.
- **Feature workflow** says whether the item follows the workflow above.
- When an item that follows the feature workflow is picked up, it moves into its
  own `docs/worklog/<feature>.md` plan, titled with the item's name, and comes
  out of the backlog. Any other item comes out of the backlog in the PR that
  does it, whose title names the item.

### Across projects

- Each item is work in its own project only. Work that another project needs
  is an item in that project's backlog.
- An item that needs another project's item names it in **Depends on**, with
  the project: "Game Bits *Profiler module*". Links don't work across
  repositories, so it is named, not linked.
- Before picking up an item, check where each item it depends on stands, and
  say so if one isn't done. Read the other project's `main` as GitHub has it,
  after fetching it (`git -C <project> fetch origin`, then
  `git -C <project> show origin/main:docs/backlog.md`), not its working tree or
  local `main`, which may be behind. Leaving the backlog doesn't mean done:
  - **Not started:** the item is still in the backlog.
  - **A feature:** a worklog is titled with the item's name. It is done once
    every CL in it is `[x]`, or its plan has been replaced by a summary.
  - **Any other item:** it is done once a commit on `main` names it
    (`git -C <project> log origin/main --grep "<item name>"`).
- An item added for another project stands on its own, in its own project's
  terms: what it does, and the constraints it must meet. It also carries a
  **Requested by** field naming the project and item that need it. That is for
  ranking only; the item's design and tests never depend on the project that
  asked for it.

## Game Bits

Game Bits is the shared base library. Every project that uses it is checked out
beside it, as a sibling directory (`../game-bits`), and finds it through the
`GB_DIR` environment variable.
- Code that knows nothing of the project using it, such as generic utilities,
  test support, or profiling, belongs in Game Bits rather than in the project.
- Game Bits code is only written in Game Bits sessions. A session in another
  project may make two kinds of change there, both docs: adding an item to its
  backlog, and improving this file or a skill on part of it (such as
  `feature-status`). Each is a PR of its own in Game Bits.
- Projects build against Game Bits' main checkout as it stands, and read this
  file from it. No session changes that checkout, so it holds only what has
  merged, as of the user's last pull (see [Local sessions](#local-sessions)).
- Game Bits is verified by its own unit tests, never by building the projects
  that use it. A change that breaks a public API says so in its backlog item,
  so each project can add its own follow-up.
- Game Bits' skills, on how to use its libraries and on parts of this
  workflow, live in its `.claude/skills/`, which a session in another project
  doesn't load. Each project has a stub skill for each of them in its own
  `.claude/skills/`, with the same `name` and `description` (which decides when
  it loads), whose body only says to read and follow
  `../game-bits/.claude/skills/<name>/SKILL.md`. A Game Bits change that adds a
  skill or changes a description says so in its PR, so each project can add or
  update its stub.

## Pull requests

Every session, local or cloud, sends its work to GitHub as pull requests (PRs)
against `main`, and the user reviews them there:
- Each CL is one PR, on a branch of its own started from `origin/main`. Once a
  CL is built, checked, and through the reviews
  [Working with the user](#working-with-the-user) calls for, the session
  commits it, pushes its branch (`git push -u origin <branch>`), and opens the
  PR (`gh pr create`). It doesn't wait for the user's approval first: the PR is
  where they review it. The PR's title and description are the CL's commit
  message: what the change is for, and what it ended up doing. They become the
  commit message on `main`, so how the change was verified goes in a comment on
  the PR instead: the checks it passed, what is left to CI, and anything left
  for the user to check by hand. What each review found is reported to the user
  in the session.
- The user approves a PR with an LGTM: a review or comment on the PR that
  says so, or a message in the session's conversation. An LGTM means the PR is
  ready to squash merge once CI is green, for every PR: a feature's CL and a
  one-CL change alike. Sessions post on GitHub as the user, so an LGTM there
  counts only if the user wrote it: everything a session posts ends with its
  tool's footer ("Generated by Claude Code"), which the user's own words don't
  have.
- Once the user approves a PR, the session that watches it (the primary
  session, for a feature's CL) squash merges it, without asking again, as soon
  as CI is green on the head the user approved and the PR has no conflict with
  `main`. The commit's title is the PR's title with its number, and its message
  the PR's description
  (`gh api -X PUT repos/<owner>/<repo>/pulls/<number>/merge` with
  `merge_method=squash`, the head as `sha`, and those as `commit_title` and
  `commit_message`, since GitHub's own squash message lists the PR's commits).
  A change pushed after the LGTM (a rebase, or a fix, such as for CI) is told to
  the user, and anything more than a rebase waits for another LGTM. No other
  session merges. No session pushes to `main`, and each pushes only its own
  branches, only to open or update its PRs.
- The session answers review comments with new commits rather than amending,
  so the user sees what changed since their last review.
- PRs are squash merged, so `main` gets one commit per CL, and its message is
  the PR's title and description. Whenever the PR changes (a review fix, a
  rebase, a change of approach), the session checks that the title and
  description still describe the final change, and the verification comment
  how it was verified, and updates them, so they are right whenever the PR
  merges.
- If `main` moves under an open PR and they conflict, the session fetches,
  rebases onto `origin/main`, and force-pushes (`git push --force-with-lease`).
- A check the session can't run itself (such as a build on another platform) is
  left to CI or to the user, and the PR's verification comment says which.
  Where the project's CI on a PR's branch is started by hand (see its
  CLAUDE.md), the session starts it
  (`gh workflow run <workflow> --ref <branch>`) once the PR is ready for
  review, and again after its last change for review, not on every push in
  between.
- Once the PR merges, the session deletes its branch on GitHub
  (`git push origin --delete <branch>`), unless GitHub already has.

### Independent and dependent work

- Independent pieces of work run in separate sessions, each with its own branch
  and PR. If two conflict, whichever merges second is rebased by its session.
- CLs that build on each other can be stacked in one session, at most three
  deep. The first CL is on the session's branch, and each one after it is on a
  branch named the same with `-2`, `-3`, ... appended, started from the branch
  below it. Its PR's base is that branch, so its diff holds only its own change.
  The session may create and push these branches, and force-push any of its own
  branches after a rebase.
- When a PR in a stack is merged, the session fetches, rebases the next branch
  onto the new `main`
  (`git rebase --onto origin/main <merged branch> <next branch>`),
  force-pushes it, and makes `main` its PR's base, before deleting the merged
  branch. A review fix lower in the stack is a new commit on that branch, and
  each branch above it is rebased and force-pushed.
- Stack a CL only when the one below it is unlikely to change much in review.
  Otherwise, wait for it to merge.

## Local sessions

A local session runs on the user's machine. It works in its own git worktree
of the project's main checkout, never in the main checkout itself, which stays
on `main` with no changes of its own:
- The worktree starts from `origin/main`, fetched first, not the local `main`,
  which is behind whenever a PR has merged since the user last pulled. Then
  the session switches into it (EnterWorktree with its `path`). The project's
  CLAUDE.md says what else a new worktree needs.

  ```
  git fetch origin
  git worktree add --no-track -b <branch> .claude/worktrees/<branch> origin/main
  ```

- Where the project needs testing by hand, the user tests in the worktree, so
  the session gives them its path.
- Review comments, CI results, and the merge reach the session through its app
  where the app watches the PR, and otherwise through the user.
- After a PR merges, the user pulls the main checkout (`git pull` on `main`), so
  it is current. Nothing is committed there, so the pull always fast-forwards.
- Once the PR merges, the session leaves the worktree, keeping it (ExitWorktree
  with `keep`), since a session in a worktree can't run git against the main
  checkout. Then it removes the worktree and its branch from the main checkout,
  after checking that `git status` in the worktree is clean and that no shell
  is still inside it. The branch takes `-D`, since a squash merge leaves its own
  commits off `main`, so git doesn't count it as merged:

  ```
  git worktree remove .claude/worktrees/<branch>
  git branch -D <branch>
  ```

  If removal fails with "Permission denied", git has already unregistered the
  worktree. Delete the leftover folder, then run `git worktree prune`.

### Parallel sessions

Work can run in parallel sessions, each in its own worktree, with its own branch
and PR.
- Once a side session's PR is open, it sends a message to the session named in
  its prompt with the PR's link, its branch, and a short summary of the change
  and how it was verified.
- Message exactly the session named in the prompt (such as `XTouch utility
  buttons [0eff92]`). If the prompt names none, or that session isn't
  reachable, tell the user instead of picking another session.

When a session starts a side task, whether by spawning it directly or by
suggesting one the user can start later, **call ListAgents first**, before
writing the prompt. Its first line ("This session is `<name> [<hash>]`") is the
only way to learn this session's name and reference, which differ in every
session. The prompt must be self-contained and include the project's parallel
session rules along with that name and reference; without it, the side session
is stranded and has to ask the user who to message.

## Cloud sessions

A cloud session (Claude Code on the web) works in its own fresh clone of each
repository it was given, on a branch named for the session, with no access to
the user's machine. It follows [Pull requests](#pull-requests), and also:
- It subscribes to each PR it opens, so review comments and CI results reach
  it.
- In a project built on Game Bits, it builds against its Game Bits clone, which
  it leaves at `origin/main`, so it builds only merged code, as a local session
  does.

## Tests

- Test against fakes that hold state, not mocks. A test checks what the code
  produced and how it responded, rather than scripting the calls it makes
  (no `EXPECT_CALL` sequences), so it doesn't break when an implementation
  changes how it gets there.
- Tests never wait on real time. Time comes from something the test controls.

## C++ style

Beyond the Google C++ style guide
(https://google.github.io/styleguide/cppguide.html) and clang-format:
- All comments are `//` style (not `///` or `/*...*/`).
- Comments on a public API say what it does and what a caller needs to know to
  use it correctly, not how it works. Implementation comments only explain what
  isn't obvious from the code itself.
- Comments describe the code as it is, and stand on their own. Where a fact
  came from (a trace, a test run, a review, a date) and the history that led to
  the code belong in the commit message or the worklog, not the comment.
- A comment that follows code at the same indent level has a blank line above
  it. A comment that opens a block (right after a `{`) doesn't need one.
- Sections in a file are separated by `//=====` blocks (extending to column 80)
  surrounding descriptive text: a one line section description, and if
  necessary further description in additional paragraphs. Sections within a
  class, or between groups of related functions, use `//-----` blocks the same
  way.
- Always use a brace block for the body of `if`, `else`, `for`, `while`, `do`,
  and similar statements, even when the body is a single statement. This keeps
  crash callstacks accurate to the line, and lets breakpoints be set on the body
  separately from the condition.
- Outside tests, don't use a macro that returns from the function using it,
  such as `ABSL_RETURN_IF_ERROR` or `ASSIGN_OR_RETURN`. Write the check and the
  `return` out, so the early exit is visible and a breakpoint can be set on it.
  In a test, such a macro only ends the test, so it may be used there.
- A condition (of `if`, `while`, `for`, `?:`, and the like) is a `bool`
  expression, written out. It is never a declaration or an assignment
  (`if (auto* x = Find())`, `while ((c = Next()))`), and never a value
  converted to `bool` implicitly, such as a pointer, a smart pointer, or a
  `std::optional`: compare it or ask it (`x != nullptr`, `value.has_value()`).
  Declare the variable on the line above, or in the statement's initializer
  with the condition after it (`if (auto it = map.find(key); it != map.end())`).
- Don't use `size_t`. Use `int` for indexing, counts, and arithmetic, or a
  sized signed type like `int64_t` when the range needs it. Unsigned types are
  for opaque IDs and bit patterns. Cast container sizes at the boundary:
  `const int count = static_cast<int>(items.size());`.
- A time, or any other quantity with a unit, held as a plain number rather
  than a type that carries its unit (such as `absl::Duration`) names the unit:
  `kTimeoutSecs`, `delay_ms`.
- Mutable globals, including file-local ones in an anonymous namespace, take a
  `g_` prefix, and static data members and function-local statics take `s_`.
  Constants use `kName`.
- Include the header that declares a type rather than forward declaring it.
  Forward declarations are only for breaking an include cycle within a library,
  or a circular reference within the header itself.
- A class that keeps an object it doesn't own takes and holds it by pointer
  (`T* const`), not reference, so call sites show `&` and its uses show `->`.
  A reference member hides that the object lives elsewhere. The constructor's
  comment says how long it must live ("`reaper` must outlive this").
- No leading `::` on a name (`&::Name`, `decltype(::Name)`) unless something
  else in scope has the same name. Namespace scope `using` declarations are
  the exception, as in the Google style guide (`using ::testing::IsEmpty;`).
  Avoid such conflicts where that isn't awkward.
- Keep a returned pointer as a pointer. Don't dereference it into a reference
  (`T& x = *FindX(...)`) to show it can't be null: store it in a `T*` and use
  `->`, with a short comment if whether it can be null isn't clear.
- Take a string input parameter as `std::string_view`, even when the function
  keeps a copy. The parameter is part of the abstraction, so it doesn't follow
  from how the implementation happens to work, and most strings are small
  enough that the copy doesn't matter. Take a `std::string` by value, to
  `std::move` it, only when the string can be arbitrarily big (such as text to
  parse) or the copy is a real performance concern (many calls, or an inner
  loop). Don't take `const std::string&`, which assumes the caller has a
  `std::string`. Code wholly within one `.cc` knows both sides of the call, but
  follows this too, for consistency.
- Use member pointers, templates, and similar tricks to share code only when
  the shared logic is substantial. A few duplicated lines written out case by
  case are often easier to read and maintain.
- No exceptions, which Abseil doesn't support either. Don't use APIs whose
  failure is a throw, such as `.at()`. For a lookup, use `operator[]` when
  creating the entry is harmless (and don't hold a reference from one across
  another, as an insert can rehash), and otherwise `find()`, handling the miss:
  a test failure in test code, a returned error, or a `CHECK` if it is truly
  unrecoverable.
- A local helper is a private member function, not a one-off lambda inside
  another function. Lambdas are for APIs that need a callable, ideally as a thin
  call to a member function.
- Keep hierarchies shallow. For a capability some subclasses need, add a
  protected virtual that does nothing by default to the existing base, rather
  than an intermediate base class. A virtual meant to be overridden is
  `protected`, never `private`.
- Prefer existing libraries over hand-rolled utilities: Game Bits itself, then
  Abseil and the other Google open source libraries vendored in Game Bits'
  `third_party/`.
- Where Abseil and the C++ standard library both have a type, use Abseil's:
  `absl::Span`, not `std::span`.
- Don't use iostreams. Build text in a `std::string` with Abseil's string
  utilities (`absl::StrCat`, `absl::StrAppend`, `absl::StrFormat`), and write
  files through Game Bits' `gb/file` when an abstraction over writing is
  needed.
- Keep platform-specific code out of shared code: no `#ifdef _WIN32` (or other
  platform check) around code in an otherwise portable file. Put what differs
  behind a small platform independent interface in its own header, and
  implement it once per platform, each in a file named for its platform: `win_`
  for Windows, `posix_` for POSIX systems such as Linux and macOS, `linux_` for
  what only Linux has (such as `/proc`), `web_` for the web (Emscripten), and
  `gen_` for a generic one on the standard library alone, for any platform
  without its own. The build picks which file to compile.
  Platform-specific tests are named the same way (`win_thread_test.cc`). Game
  Bits' `gb/thread/thread.h` and `gb/base/stdio_file.h` work this way.
  - Windows headers (`<windows.h>` and the rest of the Windows SDK) define
    macros that break portable code, so they are only ever included by `win_`
    `.cc` files, last, after a `// MUST be last` comment. Never include one in
    a header.
  - Compiler checks (`_MSC_VER`, `__clang__`) may stay inline, as they are
    much harder to separate out: choosing a compiler's header for an
    intrinsic, or silencing a compiler's warnings. They are kept to the few
    lines that differ.
- Files in the working tree use CRLF line endings (git `core.autocrlf` is true);
  leave them that way. In Git Bash, `sed -i` rewrites files as LF-only, so
  prefer the Edit tool. If sed is used, restore CRLF afterwards (watch for files
  without a trailing newline) and check `git diff --stat`.
