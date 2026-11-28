# Ticket selection coordinator

The isolated coordinator owns one lookup, a copied full identity key and a
monotonic provider request. Scripted port controls test stale/misbound completion
ordering, fixed result-drain bounds, queue admission retries, optional observation
commit truth, trusted clock loss and strict selected-ticket expiry. Two separate
native processes remember and cold-recall through the real SQLite provider.

The target uses two ASan/UBSan C++ translation units and no common runtime. It
does not authenticate observations, wire a worker or adapter, encrypt, or prove
recipient acceptance. Host metadata size excludes provider/thread/library state
and payload capacity. Ticket bytes are absent from reports and logs.
