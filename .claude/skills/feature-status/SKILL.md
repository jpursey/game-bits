---
name: feature-status
description: How the primary session of a feature built as several CLs publishes and keeps the feature's status page (the workflow's Status page) - the page's fixed layout, the status document it shows, and the rules for what goes where and when it is updated. Use when a session starts the first child session for a feature's CLs, when the user asks for a status page for a set of PRs, and every time the session updates the page (a child's report, a review, a CI result, a merge, or a decision), in Game Bits or any project built on it.
---

# Feature status page

The workflow's [Status page](../../../docs/workflow.md#status-page) says why a
feature has one and when it is updated. This skill is the page itself: its
layout, the document it shows, and the rules for keeping it right. The user
reads it instead of asking where things stand, so a wrong page costs them a
review of something that wasn't ready.

The layout is fixed. The user chose it, so don't redesign it, restyle it, or add
sections to it unless they ask.

## Files

Beside this file:
- `status-page.html`: the page. It shows one document from its artifact's
  database, `status/current`, live.
- `validate-status.js`: validates a status document against the page.

## What the page shows

Top to bottom:
- **The title**, and when the document was last written.
- **Counts** beside the title: merged, need you, in progress, not started.
- **The strip:** a station for each CL that isn't merged, in the plan's order,
  colored by state (pink for one that needs the user). Merged CLs are only
  counted.
- **Your move:** what needs the user now.
- **Waiting on**, and **Next**.
- **PRs:** every PR the feature opened.
- A link to the plan.

## Publishing it

Once, when the first children start:
1. Copy `status-page.html` to the session's scratchpad, unchanged. Keep the
   status document there too, as `current.json`.
2. Load the `artifact-capabilities` skill, then publish the copy with the
   Artifact tool, with the database capability and one rule: the `status`
   collection is read by anyone who can view the page and written only by its
   owner (`{"db": {"rules": [{"path": "status", "read": "view", "write":
   "admin"}]}}`). The page is the user's own and stays private.
3. Write the first document (below) to collection `status`, document `current`,
   with the ArtifactData tool.
4. Give the user the link.

After that the page is never published again for a status change. Every update
writes the whole document: change `current.json`, validate it, then `set` it
with `if_version`, the version the last write returned.

Where the session can't publish an artifact, it keeps the same sections, in the
same order and by the same rules, in a Markdown file the user can open.

## The status document

```json
{
  "headline": "Debugger",
  "updated": "Dec 10, 16:35 UTC",
  "plan": "https://github.com/<owner>/<repo>/blob/main/docs/worklog/<feature>.md One sentence, at most.",
  "your_move": [
    {"label": "#175", "link": "https://github.com/<owner>/<repo>/pull/175",
     "text": "Review: what the PR does, in a sentence. +58/-39. CI green at 35abb7f."}
  ],
  "waiting_on": ["CI on #177.", "CL7's child: building, no PR yet."],
  "next": ["Merge #175 on your LGTM."],
  "cls": [
    {"id": "CL1", "short": "Stops", "title": "Stops", "state": "merged",
     "pr": "https://github.com/<owner>/<repo>/pull/128"}
  ],
  "prs": [
    {"title": "#175 ozzy/app: The PR's title", "state": "Ready for your review: CI green at 35abb7f.",
     "link": "https://github.com/<owner>/<repo>/pull/175"}
  ]
}
```

- `headline` is the feature's name and never changes. It is the page's title,
  drawn large: no status goes in it.
- `updated` is when this document was written, with its time zone.
- `plan` is the plan's link, then at most one sentence. The page links the
  first word, so nothing comes before the link.
- `your_move` items have a `text`, and where there is something to open, its
  `link` and a short `label` (`#175`). Only the label is drawn as the link.
- `waiting_on` and `next` are lists of short sentences, one thing each. They
  are lists even with one item.
- `cls` has a station for each CL in the plan, in its order: a short `id`
  (`CL7`), a `short` name of two or three words for the strip, its `title`,
  its `state` (`merged`, `needs-user`, `in-progress`, or `not-started`), and
  its `pr` link once it has one. A change the user asks for after the plan was
  written is a station too, after the plan's (`F1`, `F2`, ...).
- `prs` has a row for every PR the feature opened, in this project or another
  (a backlog item in Game Bits, a plan change): its `title`, starting with its
  number (`#175 ...`, or `Game Bits #148 ...`), which is all the page links;
  one sentence of `state`, where it stands; and its `link`. Rows that aren't
  merged come first, then the merged ones, newest first. A change that has no
  PR yet has a row with an empty `link`.

## Rules

- **Update the page before telling the user.** Whenever anything changes (a
  child's report, a review, a CI result, a merge, a decision), write the
  document first. The message says what changed; the page says where everything
  stands.
- **Build `your_move` from nothing on every update.** Never edit the old list:
  go through every open PR and every open question and add what is ready.
- **Something is in Your move only when it is ready for the user:**
  - A PR: its child has nothing left to push, the primary session has reviewed
    it, every review thread has a reply, CI is green on its head, it has no
    conflict, and the user hasn't already approved that head.
  - A decision: a question only the user can answer.

  Anything still with a child, in the primary session's own review, or waiting
  on CI or on another PR to merge goes in Waiting on.
- **A station is `needs-user` exactly while it has an item in Your move.**
  Change both in the same update.
- **Each PR's row in `prs` and its station agree**, in the same update: a
  merged PR's station is `merged`, and its row says `Merged as <commit>`.
- **A change has one row in `prs`.** When its PR opens, the row it had without
  a link becomes the PR's row, with its number and link, and its station gets
  the same link as its `pr`. A new row is never added beside the old one.
- **After a decision from the user, rewrite everything it touches** in the same
  update: each Your move item, each Waiting on and Next line, and each PR's
  state. A line that still says "on hold until ..." after the answer came is
  wrong.
- **Say what is true now, briefly.** One sentence for a PR's state, one thing
  for each Waiting on and Next line. History belongs in the PR and the worklog.
- **Read the document back after writing it**: Your move, Waiting on, Next,
  each station that isn't merged, and each row that isn't merged, against the
  PRs as GitHub has them.

## Validating

Before each write:

```
node <game-bits>/.claude/skills/feature-status/validate-status.js <scratchpad>/status-page.html <scratchpad>/current.json
```

It runs the page's own script on the document and fails if the script throws
or a field has the wrong shape, such as a sentence where the page expects a
list, which stops the page drawing everything below that field. It also fails
on the rules it can check from the document alone. It doesn't know whether the
document is true: that is the read back above.

## Changing the page

Only when the user asks. Change the copy in the scratchpad, validate the current
document against it, publish it again to the same artifact, and bring the change
back to `status-page.html` here (and to this file, if the document's shape or a
rule changed) in a PR to Game Bits, so the next feature starts from it.
