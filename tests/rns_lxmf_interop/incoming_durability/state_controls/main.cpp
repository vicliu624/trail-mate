#include "chat/infra/lxmf/lxmf_incoming_receipts.h"
#include "chat/infra/lxmf/lxmf_propagation_sync.h"
#include <cassert>
#include <iostream>

int main()
{
    using namespace chat;
    using namespace chat::lxmf::runtime;
    PropagationRuntime state;
    uint8_t transient[32], message_hash[32];
    std::fill_n(transient, 32, 1);
    std::fill_n(message_hash, 32, 2);
    PropagationIdList remote;
    remote.emplace_back(transient, transient + 32);
    assert(tryRememberPropagationTransient(state, transient, false, 100, 64));
    notePropagationListingResult(state, remote, 32);
    assert(state.sync_haves.empty() && state.sync_wants.size() == 1);
    assert(state.sync_stage == PropagationSyncStage::NeedMessages);
    assert(tryRememberPropagationTransient(state, transient, true, 100, 64));
    notePropagationListingResult(state, remote, 32);
    assert(state.sync_haves.size() == 1 && state.sync_wants.empty());
    assert(state.sync_stage == PropagationSyncStage::NeedAcknowledge);
    state.sync_haves.clear();
    assert(awaitPropagationDeliveryCommit(state, transient, message_hash, 24, 5));
    assert(!commitPropagationDelivery(state, message_hash, true, 100, 64));
    assert(!commitPropagationDelivery(state, message_hash, true, 100, 64, 6));
    assert(state.sync_haves.empty() && !propagationDeliveryCommitsResolved(state));
    assert(commitPropagationDelivery(state, message_hash, true, 100, 64, 5));
    assert(state.sync_haves.size() == 1 && propagationDeliveryCommitsResolved(state));
    assert(commitPropagationDelivery(state, message_hash, false, 100, 64, 5));
    assert(!propagationDeliveryCommitRejected(state));
    assert(cancelPropagationDelivery(state, 5));
    assert(awaitPropagationDeliveryCommit(state, transient, message_hash, 24, 6));
    assert(!cancelPropagationDelivery(state, 5));
    assert(!commitPropagationDelivery(state, message_hash, true, 100, 64, 5));
    assert(!propagationDeliveryCommitsResolved(state));

    IncomingReceiptLedger<2> ledger;
    IncomingReceiptBinding binding;
    binding.message_hash.fill(2);
    binding.local_destination.fill(3);
    binding.source_destination.fill(4);
    binding.conversation_destination.fill(5);
    IncomingReceiptTransport transport;
    transport.kind = IncomingProofKind::PropagationCustody;
    transport.link_id.fill(6);
    transport.link_generation = 1;
    transport.transient_id.fill(1);
    transport.propagation_node.fill(7);
    transport.propagation_request.fill(8);
    const auto reservation = ledger.reserve(binding, transport, 1);
    assert(reservation && ledger.admit(reservation));
    MeshIncomingText incoming;
    incoming.has_reticulum_lxmf_hash = true;
    std::memcpy(incoming.reticulum_lxmf_hash, binding.message_hash.data(), 32);
    incoming.reticulum_identity = makeReticulumDestinationIdentity(binding.conversation_destination.data());
    auto release = [](const IncomingReceipt&) {};
    assert(ledger.commit(incoming, binding.local_destination.data(), IncomingDeliveryAcceptance::Volatile, release) == 1);
    assert(ledger.drainReady([](const IncomingReceipt&)
                             { return true; }) == 0);
    assert(ledger.commit(incoming, binding.local_destination.data(), IncomingDeliveryAcceptance::Persistent, release) == 1);
    assert(ledger.drainReady([&](const IncomingReceipt& receipt)
                             { return receipt.owner_token == reservation.generation && receipt.durable; }) == 1);
    std::cout << "Seen-only listing, scoped custody tokens, stale cleanup, late rejection and persistent-only PN passed\n";
}
