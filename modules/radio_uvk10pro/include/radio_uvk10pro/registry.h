#pragma once
#include "radio_uvk10pro/k10_adapter.h"
#include <string_view>

namespace radio_link::k10
{
// Compiled-in registry; no executable/resource-package loading. Instances stay
// owned by Linux composition for the whole lifetime of retained packet slots.
class Registry final : public IRadioAdapterRegistry
{
    Adapter& adapter_;

  public:
    explicit Registry(Adapter& adapter) : adapter_(adapter) {}
    std::size_t count() const override { return 1; }
    bool describe(std::size_t index, DriverDescriptor& out) const override
    {
        out = {};
        if (index) return false;
        adapter_.describe(out);
        return true;
    }
    IRadioAdapter* find(const communication::Text<48>& id) override
    {
        return id.size <= id.bytes.size() && std::string_view(id.bytes.data(), id.size) == "radio.uvk10pro" ? &adapter_ : nullptr;
    }
};
} // namespace radio_link::k10
