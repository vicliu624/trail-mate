# Delivery-ticket ingress

`f02_ticket_fields` tests the new bounded raw payload extractor. It checks actual
MessagePack byte tags, copied ownership, full identity keys, malformed fields,
truncation, duplicate keys, depth bounds and all three byte-length encodings.
The reference uses the pinned RNS MessagePack implementation. Reports contain
case names and hashes, with no ticket bytes.

This parser accepts finite expiry values structurally. The asynchronous provider
must apply a trusted clock and strict absolute expiry before admission and use.
The parser never establishes source or signature authentication. The production
observer is called only after Linux verifies the complete unicast delivery and
decodes a valid payload; it is disabled for GROUP deliveries.

The standalone parser target does not build or link the common runtime. Actual
official-packet authentication, SQLite commit and cold recall, prepared worker
ticket sending, recipient enforcement and ESP budgets require separate vertical
acceptance. The existing nine-group postage sender harness remains unchanged.
