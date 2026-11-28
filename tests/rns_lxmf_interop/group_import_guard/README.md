# Linux GROUP import correctness

This small standalone target links the complete, unmodified LinuxTmsImport
implementation, both commit overloads, LinuxTmsDocument, the actual SQLite
settings/key providers and the original OpenSSL-backed crypto port. It does not
create a Linux common runtime, replace the guard, trim the protected overload,
or stub hashing/storage. All fifteen production C/C++ translation units and the
test entry have ASan/UBSan. Unused function sections may be removed by the linker.

The primary supplies the frozen import header/implementation and central guard.
The operator captures and hashes their complete source/header dependencies into
one controlled snapshot before configuring this target. Do not build from
changing canonical source or rewrite a previous baseline diagnostic.

Each scenario runs seed, import attempt, and verification in separate cold
processes using caller-owned synthetic state. Normal and receipt-protected
commits cover unchanged metadata, rename, reorder, disabled entries, matching
full sixteen-byte destinations, replacement of one/all keyed groups, a free
slot, healing existing orphan metadata, a key added after prepare, corrupt and
duplicate stored records, duplicate metadata, and an unresolved edit journal.
Protected commits additionally cover a wrong base hash and real SQLite failure
while writing the receipt after earlier namespace mutations.

All test destinations deliberately share their last four bytes. Imported names
and display suffixes cannot select an owner. Successful imports must persist
the intended metadata and settings while retaining exact key records; protected
receipts must commit in the same transaction. Rejection must retain the complete
logical SQLite settings state, including metadata, keys, unrelated namespaces,
old receipt, timestamps and the unfenced process. The driver independently
checks a logical-row SHA using Python SQLite after the C++ assertion. A fresh
process checks the persisted digest before probing write admission. Duplicate
metadata may be rejected during complete-document validation before a plan
exists; that stage is reported explicitly.

The runner requires a source-bound build manifest with terminal zero configure
and build exits, an eligible executable path/hash, and repository-relative raw
source/header SHA256 values. Reports retain every subprocess exit, raw stdout
and stderr hash, source/executable/manifest stability, and individual observed
outcomes. Source-only checks are not acceptance. At creation this fixture is
uncompiled and no native success is claimed.

This is finite functional correctness coverage. It excludes the stopped
allocation/OOM/pressure drivers, physical devices, radio, ESP runtime behavior,
physical power cuts and distribution. The licensing publication hold remains.
