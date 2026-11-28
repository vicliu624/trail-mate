#pragma once
#include "chat/domain/lxmf_delivery_ticket.h"

namespace chat
{
// This port accepts observations; it does not authenticate them. The later
// ingress observer must prove signature and source before remember() is called.
// Queued means bounded admission only. Only a result with write_committed is a
// successful storage conclusion. Recall snapshots must be rechecked at dispatch.
class ILxmfTicketProvider
{
  public:
    virtual ~ILxmfTicketProvider() = default;
    virtual LxmfTicketAdmission remember(const LxmfDeliveryTicket&, LxmfTicketRequestBinding) = 0;
    virtual LxmfTicketAdmission recall(const LxmfTicketKey&, LxmfTicketRequestBinding) = 0;
    virtual bool takeResult(LxmfTicketResult&) = 0;
    // Generations may stay equal or increase during one provider lifetime.
    virtual bool advanceGeneration(uint64_t generation) = 0;
};
} // namespace chat
