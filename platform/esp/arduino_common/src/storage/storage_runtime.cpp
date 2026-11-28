#include "platform/esp/arduino_common/storage/storage_runtime.h"
#include "chat/time_utils.h"
#include "platform/esp/arduino_common/chat/infra/store/esp_nvs_lxmf_tickets.h"
#include "platform/esp/arduino_common/geocaching/browse_runtime.h"

#include "platform/esp/arduino_common/chat/infra/store/sd_protocol_peer_repository.h"
#include "platform/esp/arduino_common/chat/infra/store/sd_store.h"
#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#include "platform/esp/boards/board_runtime.h"
#include "platform/esp/common/memory_budget.h"
#include "platform/esp/common/storage/storage_maintenance_owner.h"
#include "platform/ui/screen_runtime.h"

#include <Arduino.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace platform::esp::arduino_common::storage
{
namespace
{

constexpr uint32_t kStorageTaskStackBytes = 8U * 1024U;
constexpr UBaseType_t kStorageTaskPriority = 0;
// The provider arena is static, separate from this existing worker's heap.
// Budget the task/queue controls and payload as well as its 8192-byte stack.
// The allowance covers allocator metadata conservatively, not NVS internals.
constexpr size_t kStorageAllocatorAllowance = 256U;
constexpr size_t kStorageInternalReservation = kStorageTaskStackBytes +
                                               sizeof(StaticTask_t) + sizeof(StaticQueue_t) +
                                               platform::esp::common::storage::StorageMaintenanceOwner::kQueueLength *
                                                   platform::esp::common::storage::StorageMaintenanceOwner::eventStorageBytes() +
                                               kStorageAllocatorAllowance;
constexpr size_t kStorageInternalFloor = 40U * 1024U;

struct WorkerContext
{
    chat::SdStore* chat_store = nullptr;
    chat::SdProtocolPeerRepository* peer_directory = nullptr;
    chat::MeshProtocol active_protocol = chat::MeshProtocol::Meshtastic;
};

using Owner = platform::esp::common::storage::StorageMaintenanceOwner;
using OwnerConfig =
    platform::esp::common::storage::StorageMaintenanceOwnerConfig;
using Adapter = platform::esp::common::storage::ISemanticStorageAdapter;
using Operation = platform::esp::common::storage::StorageOperation;
using OperationGeneration =
    platform::esp::common::storage::StorageOperationGeneration;
using Demand =
    platform::esp::common::storage::StorageMaintenanceDemand;
using Result = platform::esp::common::storage::StorageOperationResult;
using ResultKind =
    platform::esp::common::storage::StorageOperationResultKind;

WorkerContext s_context{};
Owner s_owner{};
std::atomic<bool> s_stop_requested{false};
std::atomic<bool> s_private_started{false};

double ticketUtc(void*) noexcept
{
    const uint32_t seconds = chat::now_epoch_seconds();
    return chat::is_valid_epoch(seconds) ? static_cast<double>(seconds) : 0.0;
}

void notifyTickets(void*) noexcept
{
    (void)s_owner.notifyPrivateWork();
}

chat::infra::EspNvsLxmfTickets s_tickets{1, {&ticketUtc, nullptr, &notifyTickets, nullptr}};

bool ticketsPending(void* context)
{
    return static_cast<chat::infra::EspNvsLxmfTickets*>(context)->pending();
}

void serviceTickets(void* context)
{
    (void)static_cast<chat::infra::EspNvsLxmfTickets*>(context)->serviceOne();
}

void stopTickets(void* context)
{
    static_cast<chat::infra::EspNvsLxmfTickets*>(context)->stop();
}

void resumeTickets(void* context)
{
    static_cast<chat::infra::EspNvsLxmfTickets*>(context)->resume();
}

Result makeResult(Operation operation,
                  OperationGeneration generation,
                  bool ok)
{
    if (ok)
    {
        return Result::completedResult(operation, generation);
    }
    if (!sd_card_ready())
    {
        return Result::failure(ResultKind::DeviceUnavailable,
                               operation,
                               generation);
    }
    return Result::failure(ResultKind::IoError, operation, generation);
}

class SdMaintenanceAdapter final : public Adapter
{
  public:
    explicit SdMaintenanceAdapter(WorkerContext& context) : context_(context) {}

    Result begin(Operation operation, OperationGeneration generation) override
    {
        // A retry keeps the backend's logical cursor and lease. Fairness may
        // choose another service only for a new owner generation; otherwise a
        // Geocaching slice could complete a generation still held by chat/peers.
        const bool retry = operation == previous_operation_ && generation == previous_generation_;
        previous_operation_ = operation;
        previous_generation_ = generation;
        next_step_ = Step::None;
        if (!retry && operation == Operation::Persist && geocaching::browse_runtime::workPending())
        {
            const bool other_pending = (context_.chat_store && context_.chat_store->persistencePending()) ||
                                       (context_.peer_directory && context_.peer_directory->persistencePending());
            if (geocaching_turn_ || !other_pending)
            {
                geocaching_turn_ = false;
                geocaching_steps_ = 8;
                next_step_ = Step::Geocaching;
                return Result::inProgressResult(operation, generation);
            }
        }
        geocaching_turn_ = true;
        if (operation == Operation::Hydrate)
        {
            const Result chat_result = hydrateChat(generation);
            if (!chat_result.completed())
            {
                return chat_result;
            }
            if (!context_.peer_directory)
            {
                return chat_result;
            }
            const auto peer_result =
                context_.peer_directory->beginMaintenance(operation, generation);
            if (!peer_result.inProgress())
            {
                return peer_result;
            }
            next_step_ = Step::HydratePeer;
            return Result::inProgressResult(operation, generation);
        }

        if (operation == Operation::Persist)
        {
            const Result chat_result = persistChat(generation);
            if (!chat_result.completed())
            {
                return chat_result;
            }
            if (!context_.peer_directory)
            {
                return chat_result;
            }
            const auto peer_result =
                context_.peer_directory->beginMaintenance(operation,
                                                          generation);
            if (!peer_result.inProgress())
            {
                return peer_result;
            }
            next_step_ = Step::PersistPeer;
            return Result::inProgressResult(operation, generation);
        }

        if (operation == Operation::Compact)
        {
            const Result chat_result = compactChat(generation);
            if (!chat_result.completed())
            {
                return chat_result;
            }
            if (!context_.peer_directory)
            {
                return chat_result;
            }
            const auto peer_result =
                context_.peer_directory->beginMaintenance(operation, generation);
            if (!peer_result.inProgress())
            {
                return peer_result;
            }
            next_step_ = Step::CompactPeer;
            return Result::inProgressResult(operation, generation);
        }

        return Result::failure(ResultKind::Cancelled, operation, generation);
    }

    Result step(Operation operation,
                OperationGeneration generation,
                const platform::esp::common::storage::StorageOperationBudget&
                    budget) override
    {
        const Step step = next_step_;
        if (step == Step::Geocaching)
        {
            if (budget.max_work_items == 0) return Result::inProgressResult(operation, generation);
            if (geocaching::browse_runtime::workPending()) geocaching::browse_runtime::step();
            // Finish the bounded batch even when contacts keep becoming dirty.
            // Otherwise one tiny index read alternates with a full persistence
            // operation. begin() gives chat/peers the next turn after this batch.
            // Each slice still returns to the owner and obeys its work budget.
            if (geocaching_steps_) --geocaching_steps_;
            if (geocaching_steps_ && geocaching::browse_runtime::workPending())
                return Result::inProgressResult(operation, generation);
            next_step_ = Step::None;
            return Result::completedResult(operation, generation);
        }
        if (step == Step::Chat)
        {
            if (!context_.chat_store)
            {
                if (!context_.peer_directory)
                {
                    next_step_ = Step::None;
                    return makeResult(operation, generation, true);
                }
                const auto peer_result =
                    context_.peer_directory->beginMaintenance(operation,
                                                              generation);
                if (!peer_result.inProgress())
                {
                    next_step_ = Step::None;
                    return peer_result;
                }
                next_step_ =
                    operation == Operation::Hydrate
                        ? Step::HydratePeer
                    : operation == Operation::Persist
                        ? Step::PersistPeer
                        : Step::CompactPeer;
                return peer_result;
            }
            const Result result = context_.chat_store->stepMaintenance(
                operation,
                generation,
                budget);
            if (!result.completed())
            {
                return result;
            }
            if (context_.peer_directory)
            {
                const auto peer_result =
                    context_.peer_directory->beginMaintenance(operation,
                                                              generation);
                if (!peer_result.inProgress())
                {
                    return peer_result;
                }
                next_step_ = operation == Operation::Hydrate
                                 ? Step::HydratePeer
                             : operation == Operation::Persist
                                 ? Step::PersistPeer
                                 : Step::CompactPeer;
            }
            else
            {
                next_step_ = Step::None;
            }
            return next_step_ == Step::None
                       ? result
                       : Result::inProgressResult(operation, generation);
        }

        if ((operation == Operation::Hydrate && step == Step::HydratePeer) ||
            (operation == Operation::Persist && step == Step::PersistPeer) ||
            (operation == Operation::Compact && step == Step::CompactPeer))
        {
            if (!context_.peer_directory)
            {
                next_step_ = Step::None;
                return Result::failure(ResultKind::DeviceUnavailable,
                                       operation,
                                       generation);
            }
            const Result result = context_.peer_directory->stepMaintenance(
                operation,
                generation,
                budget);
            if (!result.inProgress())
            {
                next_step_ = Step::None;
            }
            return result;
        }
        next_step_ = Step::None;
        return Result::failure(ResultKind::Cancelled, operation, generation);
    }

    void cancelAtStepBoundary(Operation operation,
                              OperationGeneration generation) override
    {
        if (context_.chat_store)
        {
            context_.chat_store->cancelMaintenance(operation, generation);
        }
        if (context_.peer_directory)
        {
            context_.peer_directory->cancelMaintenance(operation, generation);
        }
        next_step_ = Step::None;
    }

  private:
    enum class Step : uint8_t
    {
        None,
        Chat,
        HydratePeer,
        PersistPeer,
        CompactPeer,
        Geocaching,
    };

    Result hydrateChat(OperationGeneration generation)
    {
        if (context_.chat_store == nullptr)
        {
            return Result::completedResult(Operation::Hydrate, generation);
        }
        next_step_ = Step::Chat;
        return context_.chat_store->beginMaintenance(
            Operation::Hydrate,
            generation);
    }

    Result compactChat(OperationGeneration generation)
    {
        if (context_.chat_store == nullptr)
        {
            return Result::completedResult(Operation::Compact, generation);
        }
        next_step_ = Step::Chat;
        return context_.chat_store->beginMaintenance(
            Operation::Compact,
            generation);
    }

    Result persistChat(OperationGeneration generation)
    {
        if (context_.chat_store == nullptr)
        {
            return Result::completedResult(Operation::Persist, generation);
        }
        next_step_ = Step::Chat;
        return context_.chat_store->beginMaintenance(
            Operation::Persist,
            generation);
    }

    WorkerContext& context_;
    Operation previous_operation_ = Operation::None;
    OperationGeneration previous_generation_ = 0;
    Step next_step_ = Step::None;
    bool geocaching_turn_ = true;
    uint8_t geocaching_steps_ = 0;
};

SdMaintenanceAdapter s_adapter(s_context);

bool admitOwner(void*)
{
    return ::platform::esp::common::memory::admit("storage_owner",
                                                  kStorageInternalReservation,
                                                  0,
                                                  0,
                                                  kStorageInternalFloor,
                                                  0);
}

uint32_t ownerNow(void*)
{
    return millis();
}

const char* operationName(Operation operation)
{
    if (operation == Operation::Hydrate)
    {
        return "hydrate";
    }
    if (operation == Operation::Persist)
    {
        return "persist";
    }
    return "compact";
}

void ownerStarted(void*,
                  Operation operation,
                  OperationGeneration generation)
{
    if (operation == Operation::Persist) return;
    Serial.printf("[Storage] owner begin mode=%s generation=%lu active_protocol=%u\n",
                  operationName(operation),
                  static_cast<unsigned long>(generation),
                  static_cast<unsigned>(s_context.active_protocol));
}

void ownerFinished(void*,
                   Operation operation,
                   OperationGeneration generation,
                   ResultKind result,
                   uint32_t elapsed_ms,
                   uint32_t stack_free_bytes)
{
    // Geocaching schedules small persistence steps continuously. Keep errors
    // and stalls visible without printing two lines for every successful step.
    if (operation == Operation::Persist && elapsed_ms < 1000 &&
        (result == ResultKind::Completed || result == ResultKind::InProgress)) return;
    Serial.printf("[Storage] owner end mode=%s generation=%lu ok=%u result=%u "
                  "elapsed_ms=%lu stack_free_bytes=%lu\n",
                  operationName(operation),
                  static_cast<unsigned long>(generation),
                  (result == ResultKind::Completed ||
                   result == ResultKind::InProgress)
                      ? 1U
                      : 0U,
                  static_cast<unsigned>(result),
                  static_cast<unsigned long>(elapsed_ms),
                  static_cast<unsigned long>(stack_free_bytes));
}

bool startupGateSatisfied()
{
    return ::platform::esp::boards::storageStartupGateSatisfied();
}

void configureOwner()
{
    // Construct and seal callback/context wiring before the task can run. The
    // worker survives Stop, so subsequent lifecycles never rewrite this config.
    static const bool configured = []
    {
        const bool shared_storage_topology =
            ::platform::esp::boards::storageCapabilities()
                .requiresDisplayTransactionGate();

        OwnerConfig config{};
        config.task_name = "storage_owner";
        config.stack_bytes = kStorageTaskStackBytes;
        config.priority = kStorageTaskPriority;
        config.core = 1;
        config.startup_gate = shared_storage_topology
                                  ? platform::esp::common::storage::StorageStartupGate::
                                        DisplayTransaction
                                  : platform::esp::common::storage::StorageStartupGate::Immediate;
        config.context = &s_context;
        config.adapter = &s_adapter;
        config.admit = &admitOwner;
        config.now = &ownerNow;
        config.on_started = &ownerStarted;
        config.on_finished = &ownerFinished;
        config.private_context = &s_tickets;
        config.private_pending = &ticketsPending;
        config.private_step = &serviceTickets;
        config.private_stop = &stopTickets;
        config.private_resume = &resumeTickets;
        s_owner.configure(config);
        return true;
    }();
    (void)configured;
}

} // namespace

bool prepare_deferred_storage()
{
    configureOwner();
    if (s_stop_requested.load(std::memory_order_acquire)) return false;
    if (!s_owner.prepareTask()) return false;
    if (!s_private_started.load(std::memory_order_acquire))
    {
        if (!s_owner.resumePrivateWork()) return false;
        s_private_started.store(true, std::memory_order_release);
    }
    (void)s_owner.notifyPrivateWork();
    return true;
}

chat::infra::EspNvsLxmfTickets& lxmf_ticket_provider() { return s_tickets; }

void start_deferred_storage(chat::SdStore* chat_store,
                            chat::SdProtocolPeerRepository* peer_store,
                            chat::MeshProtocol active_protocol)
{
    if (s_stop_requested.load(std::memory_order_acquire)) return;
    (void)prepare_deferred_storage();
    if (s_owner.isArmed())
    {
        return;
    }

    if (!chat_store && !peer_store)
    {
        Serial.printf("[Storage] maintenance skipped backend=ram\n");
        return;
    }

    s_context.chat_store = chat_store;
    s_context.peer_directory = peer_store;
    s_context.active_protocol = active_protocol;
    (void)s_owner.arm(millis(), startupGateSatisfied());
}

void tick_deferred_storage()
{
    if (s_stop_requested.load(std::memory_order_acquire)) return;
    // Retry task/resume admission independently of SD and the display gate.
    if (!s_private_started.load(std::memory_order_acquire))
        (void)prepare_deferred_storage();
    else
        (void)s_owner.notifyPrivateWork();
    if (!s_owner.isArmed())
    {
        return;
    }

    Demand demand{};
    demand.persistence_pending =
        geocaching::browse_runtime::workPending() ||
        (s_context.chat_store &&
         s_context.chat_store->persistencePending()) ||
        (s_context.peer_directory &&
         s_context.peer_directory->persistencePending());
    demand.compaction_pending =
        (s_context.chat_store &&
         s_context.chat_store->compactionPending()) ||
        (s_context.peer_directory &&
         s_context.peer_directory->compactionPending());
    (void)s_owner.submitTick(millis(),
                             ::platform::ui::screen::is_sleeping(),
                             ::platform::ui::screen::is_saver_active(),
                             startupGateSatisfied(),
                             demand);
}

void stop_deferred_storage()
{
    s_stop_requested.store(true, std::memory_order_release);
    s_tickets.requestStop();
    (void)s_owner.requestStop();
}

bool deferred_storage_stopped()
{
    return s_owner.stopped() && s_tickets.state() == chat::infra::EspNvsLxmfTickets::State::Stopped;
}

void resume_deferred_storage()
{
    if (!deferred_storage_stopped()) return;
    s_private_started.store(false, std::memory_order_release);
    s_stop_requested.store(false, std::memory_order_release);
    (void)prepare_deferred_storage();
    start_deferred_storage(s_context.chat_store, s_context.peer_directory, s_context.active_protocol);
}

bool hydration_active()
{
    return s_owner.hydrationActive();
}

bool initial_hydration_pending()
{
    return s_owner.initialHydrationPending();
}

bool initial_hydration_ready()
{
    return s_owner.initialHydrationReady();
}

RuntimeDiagnostics runtime_diagnostics()
{
    const auto snapshot = s_owner.snapshot();
    RuntimeDiagnostics result{};
    result.state = static_cast<uint8_t>(snapshot.state);
    result.active_operation = static_cast<uint8_t>(snapshot.active_operation);
    result.pending_operation = static_cast<uint8_t>(snapshot.pending_operation);
    result.retry_attempt = snapshot.retry_attempt;
    result.flags = (s_owner.isArmed() ? 1U : 0U) |
                   (s_owner.initialHydrationReady() ? 2U : 0U) |
                   (s_owner.initialHydrationPending() ? 4U : 0U) |
                   (snapshot.startup_gate_satisfied ? 8U : 0U) |
                   (sd_card_ready() ? 16U : 0U) |
                   (s_owner.hydrationActive() ? 32U : 0U);
    result.generation = snapshot.generation;
    result.retry_due_ms = snapshot.retry_due_ms;
    return result;
}

bool consume_hydration_ready()
{
    return s_owner.consumeHydrationReady();
}

} // namespace platform::esp::arduino_common::storage
