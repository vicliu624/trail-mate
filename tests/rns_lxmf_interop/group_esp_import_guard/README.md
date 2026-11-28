# ESP GROUP configuration replacement guard

This standalone Linux-hosted target compiles the complete ESP SD TMS runtime,
the actual settings and BLE extensions, core TMS codec, GROUP ownership guard
and GROUP edit journal. It copies both complete atomic-file functions from the
production fixed-slot journal without changing their bodies. The existing
complete-TMS fixture supplies typed NVS, runtime settings and Wi-Fi ports; an
in-memory SD port records every mutation. Reset-only legacy cleanup and the
device restart boundary are unexecuted assertion collaborators.

The probe exercises accepted rename, reorder, disabled groups, orphan repair
and additional metadata, plus rejected replacement at startup, backup restore,
web commit and recovery-file promotion. It also checks Prepared, Aborted and
Committed add/delete/rotation journals against both before/after metadata and
keys, then executes the actual recovery owner. Third-party keys, unrelated
metadata, other orphaned keys and invalid journal CRCs must fail before any
independent settings commit or SD mutation.

Every valid journal scenario reloads its resulting SD metadata and checks the
complete restored key bytes (or actual absence). A web-candidate time-of-check
control validates first, commits a real GROUP journal edit, then verifies that
the stale web candidate is rejected without changing either persistent owner.

Partial legacy documents first classify without side effects, then apply against
the loaded migration baseline. Ownership rejection preserves all state. A
separate I/O test records that valid legacy admission can already have replayed
independent settings when a later file rename fails; it verifies a real retry
instead of claiming a cross-store rollback.

Configure this directory into a dedicated build cache and build only
`group_esp_import_guard`. All its C and C++ translation units use ASan and UBSan.
This is software correctness evidence with explicit storage collaborators; it
does not certify physical SD, flash durability, stack high-water marks or the
complete F03 requirement.
