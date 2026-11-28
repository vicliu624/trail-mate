# Production Linux delivery postage

The `f02_postage_core` target compiles the production streaming workblock, fixed
Linux SHA backend and integer Q8 target conversion. It checks the pinned official
RNS 1.6.0 workblock for both propagation (1000 rounds) and delivery (3000 rounds),
all supported Q8 targets, inclusive target comparison, input-hash gates and the
four-round poll ceiling. It does not include the frozen prototype headers.

Use one cache at `.codex-build/rns-acceptance/linux-delivery-postage`. Configure
with CMake, build only `f02_postage_core`, then run `reference_core.py` with
`--probe <cache>/f02_postage_core --output <evidence>/core-result.json` using the
pinned environment from `../requirements-reference.txt`. ASan/UBSan and stack
usage are enabled; system OpenSSL is an explicit external implementation.

This small target establishes shared-core behavior only. Real directory
persistence, asynchronous sender, authenticated ticket ingestion, official
enforcing recipient and ESP backend acceptance remain separate requirements.
