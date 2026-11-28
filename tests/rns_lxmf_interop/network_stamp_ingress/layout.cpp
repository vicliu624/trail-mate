#include "chat/infra/reticulum/network_stamp_ingress.h"
#include "chat/infra/reticulum/network_stamp_jobs.h"
#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_announce_ingestor.h"
namespace r = chat::reticulum;
extern "C" const unsigned network_ingress_layout[] = {
    sizeof(r::NetworkStampIngress), sizeof(r::NetworkStampState), sizeof(r::NetworkStampObservation),
    sizeof(r::NetworkStampIngressOptions), sizeof(r::VerifiedAnnounceApplicationView), sizeof(r::NetworkStampJobs),
    sizeof(r::NetworkStampIngress) + sizeof(r::NetworkStampJobs) + sizeof(r::VerifiedAnnounceApplicationView),
    sizeof(chat::lxmf::runtime::AnnounceIngestor), sizeof(r::AnnounceVerifier),
    sizeof(chat::lxmf::runtime::AnnounceIngestResult)};
static_assert(sizeof(r::NetworkStampIngress) <= 4096, "Keep ingress ownership bounded");
