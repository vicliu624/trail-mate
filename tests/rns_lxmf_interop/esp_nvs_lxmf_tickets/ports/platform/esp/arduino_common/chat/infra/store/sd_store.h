#pragma once
#include "platform/esp/common/storage/storage_contracts.h"
#include <atomic>
namespace chat
{
class SdStore
{
  public:
    std::atomic<unsigned> begins{0};
    bool persistencePending() const { return false; }
    bool compactionPending() const { return false; }
    auto beginMaintenance(platform::esp::common::storage::StorageOperation op, uint32_t generation)
    {
        ++begins;
        return platform::esp::common::storage::StorageOperationResult::completedResult(op, generation);
    }
    auto stepMaintenance(platform::esp::common::storage::StorageOperation op, uint32_t generation,
                         const platform::esp::common::storage::StorageOperationBudget&)
    {
        return platform::esp::common::storage::StorageOperationResult::completedResult(op, generation);
    }
    void cancelMaintenance(platform::esp::common::storage::StorageOperation, uint32_t) {}
};
} // namespace chat
