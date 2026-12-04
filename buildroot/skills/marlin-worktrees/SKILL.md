---
name: marlin-worktrees
description: Use when working in several git worktrees of Marlin at once. List them, find the ones related to a PR, compare or move commits between them, and clean up finished ones.
---

# Marlin Worktrees

Each worktree is a separate checkout of one clone, so several branches can be built or tested side by side. They share one object store: a commit made in any worktree is visible from every other, with no fetching. `buildroot/bin/mfwt` adds the missing overview. Run it from the clone or any worktree.

## Where worktrees go

`mfwt add` creates worktrees under `<clone>WT` beside the clone (for a clone named `Marlin`: `../MarlinWT`). To use another location:

```bash
git config mfwt.root ~/work/marlin-worktrees      # or export MFWT_ROOT
```

The base for ahead/behind counts is `upstream/bugfix-2.1.x`, falling back to `origin/bugfix-2.1.x` (override with `MFWT_BASE`).

## See everything

```bash
buildroot/bin/mfwt ls              # name, branch, ahead/behind the base, state
buildroot/bin/mfwt ls -p           # add PR number and state (needs the gh CLI)
buildroot/bin/mfwt ls -m scara     # only worktrees whose name or branch contains "scara"
```

States: `dirty` (uncommitted changes), `merged` (every commit is already in the base, by patch), `at-base` (nothing beyond the base), `busy` (rebase, merge or cherry-pick in progress), `locked`, `?` (too far from the base to check).

## Start from a PR

```bash
buildroot/bin/mfwt add 27754       # fetches the PR; worktree pr27754 on branch pr/27754
buildroot/bin/mfwt add my-fix      # new branch my-fix from the base, in <root>/my-fix
buildroot/bin/mfwt add old-work my-old-branch   # check out an existing branch (not one already checked out elsewhere)
```

## Find everything related to a PR

```bash
buildroot/bin/mfwt group 27754       # worktrees and local branches that share work with the PR
buildroot/bin/mfwt group -v 27754    # also list the commits that are not in the PR
buildroot/bin/mfwt group my-fix      # same, relative to a worktree or any ref
```

Commits are matched by patch, so rebased, merged and cherry-picked copies count as the same work. Each match is `same tip`, `superseded` (everything it has is in the PR), `contains` (the PR plus more), or `diverged` (some shared, some different). Branches more than 300 commits from the base are skipped.

## Compare and move commits

```bash
buildroot/bin/mfwt cmp feature-a feature-b          # what is only in each, and what they share
git range-diff feature-a...feature-b                # how the shared commits differ
buildroot/bin/mfwt pick feature-b 3f2a9c1 7d41e08   # cherry-pick into feature-b without switching to it
buildroot/bin/mfwt pick feature-b 3f2a9c1^..7d41e08 # a range
```

`pick` refuses if the target has uncommitted changes to tracked files or an operation in progress. On a conflict, resolve it in that worktree, then `git -C <path> cherry-pick --continue`.

## Run something everywhere

```bash
buildroot/bin/mfwt each git status -sb
buildroot/bin/mfwt each -m pr git fetch --all --quiet
```

## Clean up

```bash
buildroot/bin/mfwt prune             # dry run: worktrees with nothing to lose
buildroot/bin/mfwt prune -n          # same, without PR lookups (no 'gh' or network)
buildroot/bin/mfwt prune -y -b       # remove them, and delete their branches
```

A worktree qualifies when it has no commits beyond the base, when its commits or their net change are already in the base (squash-merged), or when a merged or closed PR has its tip or all of its commits. The PR is found by branch name (your PRs, or `pr/<N>`) or by searching for the tip commit. Dirty worktrees are listed as kept and never removed, nor are the main checkout, the current directory, or one with a rebase or merge in progress. Each removal prints the command that restores it.
