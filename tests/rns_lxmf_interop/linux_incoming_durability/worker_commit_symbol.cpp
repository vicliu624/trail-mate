#include "chat/linux_reticulum_links.h"
#include "chat/linux_reticulum_network.h"

void incomingCommitSymbol(trailmate::linux_app::LinuxReticulumLinks& links,
                          const chat::MeshIncomingText& message, bool durable, uint32_t now,
                          trailmate::linux_app::LinuxReticulumLinks::Sender sender, void* context)
{
    links.commitIncoming(message, durable, now, sender, context);
}
void incomingNetworkTickSymbol(trailmate::linux_app::LinuxReticulumNetwork& network, uint32_t now, uint32_t utc)
{
    network.tick(now, utc);
}
