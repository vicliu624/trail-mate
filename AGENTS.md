<!-- gitnexus:start -->
# GitNexus — Code Intelligence

This project is indexed by GitNexus as **trail-mate** (138915 symbols, 307729 relationships, 300 execution flows). Use the GitNexus MCP tools to understand code, assess impact, and navigate safely.

> Index stale? Run `node .gitnexus/run.cjs analyze` from the project root — it auto-selects an available runner. No `.gitnexus/run.cjs` yet? `npx gitnexus analyze` (npm 11 crash → `npm i -g gitnexus`; #1939).

## Always Do

- **MUST run impact analysis before editing any symbol.** Before modifying a function, class, or method, run `impact({target: "symbolName", direction: "upstream"})` and report the blast radius (direct callers, affected processes, risk level) to the user.
- **MUST run `detect_changes()` before committing** to verify your changes only affect expected symbols and execution flows. For regression review, compare against the default branch: `detect_changes({scope: "compare", base_ref: "main"})`.
- **MUST warn the user** if impact analysis returns HIGH or CRITICAL risk before proceeding with edits.
- When exploring unfamiliar code, use `query({query: "concept"})` to find execution flows instead of grepping. It returns process-grouped results ranked by relevance.
- When you need full context on a specific symbol — callers, callees, which execution flows it participates in — use `context({name: "symbolName"})`.

## Never Do

- NEVER edit a function, class, or method without first running `impact` on it.
- NEVER ignore HIGH or CRITICAL risk warnings from impact analysis.
- NEVER rename symbols with find-and-replace — use `rename` which understands the call graph.
- NEVER commit changes without running `detect_changes()` to check affected scope.

## Resources

| Resource | Use for |
|----------|---------|
| `gitnexus://repo/trail-mate/context` | Codebase overview, check index freshness |
| `gitnexus://repo/trail-mate/clusters` | All functional areas |
| `gitnexus://repo/trail-mate/processes` | All execution flows |
| `gitnexus://repo/trail-mate/process/{name}` | Step-by-step execution trace |

## CLI

| Task | Read this skill file |
|------|---------------------|
| Understand architecture / "How does X work?" | `.claude/skills/gitnexus/gitnexus-exploring/SKILL.md` |
| Blast radius / "What breaks if I change X?" | `.claude/skills/gitnexus/gitnexus-impact-analysis/SKILL.md` |
| Trace bugs / "Why is X failing?" | `.claude/skills/gitnexus/gitnexus-debugging/SKILL.md` |
| Rename / extract / split / refactor | `.claude/skills/gitnexus/gitnexus-refactoring/SKILL.md` |
| Tools, resources, schema reference | `.claude/skills/gitnexus/gitnexus-guide/SKILL.md` |
| Index, status, clean, wiki CLI commands | `.claude/skills/gitnexus/gitnexus-cli/SKILL.md` |

<!-- gitnexus:end -->

# Trail Mate Agent Rules

## Shared Versus Local Rules

- This file contains repository-wide rules that are valid for every contributor and CI environment.
- Keep machine-specific paths, usernames, installed-tool locations, and personal workflow preferences in `AGENTS.local.md`. That file is intentionally ignored by Git.
- If `AGENTS.local.md` is present, read it after this file. Local rules may add environment guidance, but must not weaken the shared rules in this file.

## GitHub Issue And Project Management

- Track actionable problems discovered during agent work and development plans in GitHub Issues and the repository's GitHub Project. Search existing issues first and update or link the relevant record instead of creating duplicates.
- Before implementation, record the problem or objective, scope, priority, acceptance criteria, dependencies, and responsible task in the issue. Link the issue to the appropriate Project view; use a parent tracking issue and sub-issues for a multi-part plan.
- Keep issue evidence and Project status current when implementation starts, scope changes, a blocker is found, review is requested, or acceptance changes. Chat coordination and local notes supplement these records; they are not the sole task or progress record.
- Distinguish implementation progress, independent local acceptance, and publication. Link the source revision and relevant test results, and record failed or superseded evidence. Do not close a whole requirement on partial tests or imply a local commit is already published.
- Improve Project fields, views, and workflows when they make priorities, ownership, dependencies, or acceptance clearer. Preserve unrelated records and established workflows; coordinate shared file ownership before splitting implementation across tasks.
- When parallel tasks are authorized, allocate and reassign roles according to the current critical path. Keep code ownership, build execution, integration, and independent acceptance explicit; consolidate idle or overlapping work instead of creating duplicate tasks.
- Supervise authorized parallel tasks through their actual status, latest evidence, and running processes. A stopped chat is not a completed task: inspect its last checkpoint, continue unfinished authorized work with a concrete next action, and distinguish normal completion, dependency waits, and execution errors. Resume work from preserved state without duplicating builds or bypassing an unresolved approval or platform restriction.
- If GitHub access is unavailable, retain a concise local record, report the access limitation, and reconcile the pending issue and Project updates when access is restored.

## PlatformIO Builds, Uploads, And Monitors

- When a PlatformIO build/upload is started, let it run until it explicitly completes with success or failure. Do not impose an arbitrary time limit such as 120s or 300s.
- Never treat a tool-call timeout as the build result. The only valid build result is the PlatformIO process exit code and its final log output.
- Never use a foreground `shell_command` call as the control mechanism for long PlatformIO builds. The shell tool timeout must not become a build timeout.
- For any long build, start it as a hidden background process, redirect stdout/stderr to a log file, record the PID and log path, and poll with short commands until the process exits.
- Run PlatformIO build, upload, or monitor when it is part of the requested verification, and make sure each started process reaches a definite terminal state.
- Before starting a PlatformIO build/upload/monitor, check for existing processes for the same repository and environment. Do not start a duplicate build.
- If a tool call times out, is interrupted, or ends unexpectedly while a build/upload is running, immediately check the recorded PID and any orphaned `pio`, compiler, linker, and `.pio/build/<env>` processes before doing anything else.
- Stop only clearly matching stale processes for this repository/environment. Never use broad process kills.
- Keep serial monitoring short and bounded unless the user explicitly asks for a longer capture.
- Prefer CI/release-time artifacts for routine build outputs. Do not rebuild locally on every small change.

## ESP Stack Hygiene

- Treat large protocol, config, frame, protobuf/nanopb, and byte-buffer objects as forbidden automatic locals on ESP task stacks.
- In ESP BLE/Meshtastic hot paths, do not create local `MeshtasticBleFrame`, `meshtastic_*` frame/config objects, or large byte arrays. Use member scratch storage, fixed-depth ring slots, static storage with clear ownership, or caller-provided output storage.
- Do not introduce `std::deque` in ESP BLE/Meshtastic bridge headers. Prefer fixed-depth ring buffers with explicit full/drop policy.
- Run `python3 scripts/check_esp_stack_hygiene.py` before committing changes that touch ESP BLE, Meshtastic bridge, app config save/load, or Android BLE connection flows. On Windows, if `python`/`python3` resolves to the Microsoft Store alias, use the real Python executable path reported by `where.exe python`.
- If the stack guard fails, fix the ownership/storage model. Do not bypass it with a local exception unless the user explicitly accepts the stack budget and the reason is documented next to the exception.

## PowerShell Command Discipline

- Keep PowerShell commands short and single-purpose. Avoid dense one-liners with complex quoting, nested shells, or long chained pipelines.
- Prefer native PowerShell cmdlets end to end. Do not mix PowerShell enumeration with `cmd /c` for file or process operations.
- Use `rg`/`rg --files` for search, `git` for git state, and `apply_patch` for manual file edits.
- For repeated or complex local operations, write down the intended steps first and run them as small observable commands instead of one large opaque command.
- After any failed or timed-out command, inspect the process state before retrying.

## Documentation Language

- Write documentation in English, including the README, Changelog, release notes,
  engineering/UI guides, tool documentation and Wiki.
- Chinese documentation is allowed only under `docs/locales/zh-Hans/`.
- Keep literal UI examples, identifiers and existing links accurate; explain them
  in English outside that locale directory.

## Formatting

- Use clang-format 14 only; use a version that matches CI.
- If clang-format is not on `PATH`, use the machine-specific location documented in `AGENTS.local.md`, if available.
