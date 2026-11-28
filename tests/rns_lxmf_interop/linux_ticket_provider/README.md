# Independent Linux ticket provider

This target compiles only the new typed ticket/provider port, fixed request and
result queues, and actual Linux SQLite storage owner. It creates no common
runtime and has no authenticated observer, sender, TMS export or implicit cleanup.

The provider accepts a database path and trusted UTC clock from its owner. The
key contains the entire local source and remote destination, each sixteen bytes.
All ticket values contain sixteen bytes, including a valid all-zero test value.
Expiry is absolute and must be strictly greater than current time. Generation
and expiry are checked when an operation executes and again when a recall result
is consumed. A stale result exposes no ticket; if a write committed during a
generation change, its explicit effect flag is retained rather than claiming a
rollback. Generations cannot decrease during one provider lifetime.

`Queued` is bounded admission. `Committed` and `write_committed` describe SQLite's
confirmed transaction result. One storage thread owns the connection. Full
result queues apply backpressure; shutdown stops admission, drains accepted
writes and discards unconsumed results without deadlocking. No ticket bytes are
written to diagnostics or reports. A production observer must authenticate the
source and fields before calling this port.

Use `.codex-build/rns-acceptance/linux-ticket-provider` for this isolated cache.
Build `f02_ticket_provider`, then run `reference.py --probe <binary> --scratch
<job-dir> --output <report.json>` with the pinned reference Python environment.
Tests cover cold processes, full key isolation, expiry at result consumption,
generation cancellation, bounded queues, normal SQLite lock failure and draining
shutdown. These are normal functional cases, with no OOM or pressure driver.
The reported fixed owner size excludes path allocation, pthread stack, SQLite
and external library memory. Host tests do not establish an ESP memory budget.
