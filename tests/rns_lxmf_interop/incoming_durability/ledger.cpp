#include "chat/infra/lxmf/lxmf_incoming_receipts.h"

#include <cassert>
#include <iostream>

using namespace chat;
using namespace chat::lxmf::runtime;

static IncomingReceiptBinding binding(uint8_t value)
{
    IncomingReceiptBinding result;
    result.message_hash.fill(value);
    result.local_destination.fill(2);
    result.source_destination.fill(3);
    result.conversation_destination.fill(3);
    result.from = 10;
    result.to = 11;
    return result;
}

static MeshIncomingText message(const IncomingReceiptBinding& binding)
{
    MeshIncomingText result;
    result.has_reticulum_lxmf_hash = true;
    std::memcpy(result.reticulum_lxmf_hash, binding.message_hash.data(), 32);
    result.reticulum_identity = makeReticulumDestinationIdentity(binding.conversation_destination.data());
    result.from = binding.from;
    result.to = binding.to;
    result.source_unverified = binding.source_unverified;
    return result;
}

int main()
{
    IncomingReceiptLedger<2> ledger;
    auto a = binding(1), b = binding(2), collision = a;
    // Keep the 32-bit projection identical while the signed identity differs.
    collision.message_hash[0] ^= 1;
    auto incoming = message(a);
    IncomingReceiptTransport direct;
    direct.proof_hash.fill(7);
    direct.ingress_interface = 1;
    unsigned releases = 0, sends = 0;
    auto release = [&](const IncomingReceipt&)
    { ++releases; };
    auto send = [&](const IncomingReceipt&)
    { ++sends; return true; };
    const auto first = ledger.reserve(a, direct, 0xfffffff0);
    assert(first && first.inserted && !first.delivery_already_pending);
    assert(ledger.commit(incoming, a.local_destination.data(), true, release) == 0);
    assert(ledger.drainReady(send) == 0 && sends == 0);
    assert(ledger.admit(first));
    auto second_transport = direct;
    second_transport.proof_hash[31] ^= 1;
    const auto second = ledger.reserve(a, second_transport, 0xfffffff1);
    assert(second && second.delivery_already_pending && ledger.admit(second));
    assert(!ledger.reserve(b, direct, 100));
    assert(ledger.size() == 2);
    const auto exact_duplicate = ledger.reserve(a, direct, 100);
    assert(exact_duplicate && !exact_duplicate.inserted && exact_duplicate.delivery_already_pending);
    const auto wrong_hash = message(collision);
    assert(ledger.commit(wrong_hash, a.local_destination.data(), true, release) == 0);
    auto wrong_scope = incoming;
    wrong_scope.from ^= 1;
    assert(ledger.commit(wrong_scope, a.local_destination.data(), true, release) == 0);
    wrong_scope = incoming;
    wrong_scope.reticulum_identity.destination_hash[15] ^= 1;
    assert(ledger.commit(wrong_scope, a.local_destination.data(), true, release) == 0);
    wrong_scope = incoming;
    wrong_scope.reticulum_identity.identity_hash[15] ^= 1;
    assert(ledger.commit(wrong_scope, a.local_destination.data(), true, release) == 0);
    assert(ledger.commit(incoming, b.source_destination.data(), true, release) == 0);
    assert(ledger.drainReady(send) == 0);
    assert(ledger.commit(incoming, a.local_destination.data(), true, release) == 2);
    assert(ledger.drainReady([](const IncomingReceipt&)
                             { return false; }) == 0);
    assert(ledger.size() == 2);
    // A late failed duplicate must not erase an already durable proof owner.
    assert(ledger.commit(incoming, a.local_destination.data(), false, release) == 2);
    assert(releases == 0 && ledger.drainReady(send) == 2 && sends == 2);
    assert(ledger.size() == 0 && !ledger.admit(first));

    const auto rejected = ledger.reserve(a, direct, 100);
    assert(rejected && ledger.admit(rejected));
    assert(ledger.commit(incoming, a.local_destination.data(), false, release) == 1);
    assert(releases == 1 && ledger.size() == 0 && ledger.drainReady(send) == 0);
    const auto retry = ledger.reserve(a, direct, 0xfffffff0);
    assert(retry && ledger.admit(retry));
    assert(ledger.expire(15, 32, release) == 0);
    assert(ledger.expire(16, 32, release) == 1 && releases == 2);

    IncomingReceiptTransport link = direct;
    link.kind = IncomingProofKind::LinkPacket;
    link.link_id.fill(9);
    assert(!ledger.reserve(a, link, 0));
    link.link_generation = 1;
    const auto old_link = ledger.reserve(a, link, 0);
    assert(old_link && ledger.admit(old_link));
    link.link_generation = 2;
    const auto new_link = ledger.reserve(a, link, 0);
    assert(new_link && new_link.delivery_already_pending && ledger.admit(new_link));
    assert(ledger.cancelLink(link.link_id.data(), 1, release) == 1);
    assert(ledger.size() == 1 && !ledger.admit(old_link));
    assert(ledger.commit(incoming, a.local_destination.data(), true, release) == 1);
    assert(ledger.drainReady([&](const IncomingReceipt& receipt)
                             { return receipt.transport.link_generation == 2; }) == 1);
    assert(ledger.size() == 0);

    link.kind = IncomingProofKind::LinkResource;
    assert(!ledger.reserve(a, link, 0));
    link.resource_hash.fill(5);
    assert(!ledger.reserve(a, link, 0));
    link.resource_proof.fill(6);
    link.proof_hash.fill(0); // No packet dedup hash at aggregate completion.
    const auto resource = ledger.reserve(a, link, 0);
    assert(resource && ledger.admit(resource));
    assert(ledger.commit(incoming, a.local_destination.data(), true, release) == 1);
    assert(ledger.drainReady([&](const IncomingReceipt& receipt)
                             { return receipt.transport.resource_hash == link.resource_hash &&
                                      receipt.transport.resource_proof == link.resource_proof; }) == 1);

    const auto before_reset = ledger.reserve(a, direct, 0);
    assert(before_reset && ledger.admit(before_reset));
    assert(ledger.clear(release) == 1);
    const auto after_reset = ledger.reserve(a, direct, 0);
    assert(after_reset && !ledger.cancel(before_reset, release));
    assert(ledger.cancel(after_reset, release));
    const auto volatile_receipt = ledger.reserve(a, direct, 0);
    assert(volatile_receipt && ledger.admit(volatile_receipt));
    assert(ledger.commit(incoming, a.local_destination.data(), IncomingDeliveryAcceptance::Volatile, release) == 1);
    assert(ledger.drainReady([](const IncomingReceipt& receipt)
                             { return !receipt.durable && receipt.volatile_accepted; }) == 1);
    // A newly constructed ledger has no durable or sendable volatile state.
    IncomingReceiptLedger<2> restarted;
    assert(restarted.size() == 0 && restarted.drainReady(send) == 0);

    struct LegacyCustody final : IIncomingDeliveryCommitPort
    {
        bool accepted = false;
        void commitIncomingText(const MeshIncomingText&, bool durable) override { accepted = durable; }
    } custody;
    IIncomingDeliveryCommitPort& compatibility_port = custody;
    compatibility_port.commitIncomingText(incoming, IncomingDeliveryAcceptance::Volatile);
    assert(!custody.accepted);
    compatibility_port.commitIncomingText(incoming, IncomingDeliveryAcceptance::Persistent);
    assert(custody.accepted);
    compatibility_port.commitIncomingText(incoming, IncomingDeliveryAcceptance::Rejected);
    assert(!custody.accepted);
    std::cout << "receipt ownership, capacity, collisions, retries, Link incarnation, expiry and restart passed\n";
}
