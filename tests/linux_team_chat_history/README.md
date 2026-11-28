# Linux Team history acceptance

This standalone suite compiles the production Linux history provider, Team
snapshot codec/store, presentation source, rich-payload projector, workspace,
Team workflow, action sink and inbound activity sink/adapter. GPS UI calls and
the `ui::feedback::show_notice` boundary are replaced by test captures. Feedback
text and severity are captured; there is no radio or device connection.

```sh
cmake -S tests/linux_team_chat_history -B .codex-build/linux-team-chat-history \
  -DTEAM_HISTORY_SANITIZERS=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build .codex-build/linux-team-chat-history -j4
ctest --test-dir .codex-build/linux-team-chat-history --output-on-failure
```

The suite also participates in the Linux simulator CTest configuration. The
sanitizer option instruments the fixture and production C++ sources; system
SQLite remains the installed library.

Coverage includes full eight-byte Team ID isolation, profile-directory
isolation, chronological Text/Location/Command projection, bounded retention,
team/payload/database quotas, invalid paths, a corrupt or unrelated database,
invalid stored column types, and insert/trim/begin/commit failures. The commit
failure uses a real SQLite shared read lock rather than a mocked result. The
actual incoming event path must preserve unread on append failure and report a
warning. A successful transport send followed by append failure must report a
warning and remain successful, so the workflow cannot retry the send as failed.
The two Team-only UI send branch bodies are copied verbatim from the controller
at configure time, with source/body/generated hashes and line locations in
`team_ui_branches.json`. They run against the real workflow and SQLite failure,
then the actual feedback queue/policy/runtime drains the captured notices. Each
branch must leave one visible storage warning after a failed append, and one
normal Sent notice after a successful append. The existing result fields carry
`ok=true, failure=StorageError` for the local-history warning; this preserves the
actual send success while preventing the controller from overwriting it.
The capture-to-runtime conversion checks text/severity selection. It does not
execute the production feedback bridge, verify the 5000 ms duration, or run the
LVGL presenter.

The cold-process driver runs four separate OS processes: committed write,
production read/projection, exit with an uncommitted write, and production
read/projection again. The writer exits without running store destructors, so
the evidence does not depend on cleanup flushing pending writes. This covers
process termination and SQLite transaction recovery; it does not simulate
physical power loss or filesystem/device firmware failures.

Production storage is `team-chat.sqlite3` under the same resolved settings root
as `team.snapshot`. The default policy keeps the latest 128 entries per Team,
up to 32 Teams, with a 4096-byte payload limit and a 32 MiB database page budget.
The rollback journal can temporarily consume additional disk space. An append
returns true only after the insert and retention trim commit together. Failures
never switch to the demo RAM provider. Calls belong to the serialized UI owner.

The shared port has no message identity or sequence token, so this provider does
not invent deduplication or automatic retries. It preserves each accepted append.
The patch does not change Team wire acknowledgements or network send counts.
RAM-only history from an already terminated older process cannot be recreated
from its unread count. No synthetic rows or migration of private device data are
performed by this suite.

The empty-history controller guard is source-reviewed separately. This suite
exercises the real empty projection and preserved snapshot count, but does not
execute the full controller or LVGL lifetime. The exact extracted send branches
and real queue drain prove notice selection; on-device rendering is not covered.
