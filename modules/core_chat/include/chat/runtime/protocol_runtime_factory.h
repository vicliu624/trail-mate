#pragma once

#include "chat/infra/mesh_protocol_traits.h"
#include "chat/runtime/mesh_protocol_facade.h"
#include "chat/runtime/protocol_runtime.h"

namespace chat::runtime
{

class FixedProtocolRuntimeContextProvider final : public IProtocolRuntimeContextProvider
{
  public:
    explicit FixedProtocolRuntimeContextProvider(RuntimeContext context)
        : context_(context)
    {
    }

    RuntimeContext runtimeContext() const override
    {
        return context_;
    }

    void setRuntimeContext(RuntimeContext context)
    {
        context_ = context;
    }

  private:
    RuntimeContext context_{};
};

struct ProtocolRuntimeSelection
{
    IProtocolRuntime* meshtastic = nullptr;
    IProtocolRuntime* meshcore = nullptr;
    IProtocolRuntime* reticulum = nullptr;
};

struct ProtocolRuntimeBundle
{
    MeshProtocol protocol = MeshProtocol::Meshtastic;
    IProtocolRuntime* runtime = nullptr;
    IProtocolEffectExecutor* executor = nullptr;
    const IProtocolRuntimeContextProvider* context_provider = nullptr;

    bool valid() const
    {
        return runtime != nullptr && executor != nullptr && context_provider != nullptr;
    }

    MeshProtocolFacade createFacade(
        ProtocolEffectWorkspace& workspace,
        ProtocolProjectionPolicy projection_policy =
            ProtocolProjectionPolicy::CaptureAppFacing) const
    {
        return MeshProtocolFacade(*runtime,
                                  *executor,
                                  *context_provider,
                                  workspace,
                                  projection_policy);
    }
};

inline MeshProtocol protocolRuntimeProductProtocol(MeshProtocol protocol)
{
    return infra::canonicalMeshProtocol(protocol);
}

inline IProtocolRuntime* selectProtocolRuntime(MeshProtocol protocol,
                                               const ProtocolRuntimeSelection& selection)
{
    switch (protocolRuntimeProductProtocol(protocol))
    {
    case MeshProtocol::Meshtastic:
        return selection.meshtastic;
    case MeshProtocol::MeshCore:
        return selection.meshcore;
    case MeshProtocol::Reticulum:
        return selection.reticulum;
    default:
        return nullptr;
    }
}

inline ProtocolRuntimeBundle protocolRuntimeFor(
    MeshProtocol protocol,
    const ProtocolRuntimeSelection& selection,
    IProtocolEffectExecutor& executor,
    const IProtocolRuntimeContextProvider& context_provider)
{
    ProtocolRuntimeBundle bundle{};
    bundle.protocol = protocolRuntimeProductProtocol(protocol);
    bundle.runtime = selectProtocolRuntime(protocol, selection);
    bundle.executor = &executor;
    bundle.context_provider = &context_provider;
    return bundle;
}

} // namespace chat::runtime
