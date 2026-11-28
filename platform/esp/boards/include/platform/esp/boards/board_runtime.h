#pragma once
#include "sys/epoch_observation_types.h"

#include <cstdint>
#include <ctime>

class BoardBase;
class GpsBoard;
class LoraBoard;
class MotionBoard;

namespace platform::esp::boards
{

struct AppContextInitHandles
{
    AppContextInitHandles(BoardBase* board_in = nullptr, LoraBoard* lora_board_in = nullptr,
                          GpsBoard* gps_board_in = nullptr, MotionBoard* motion_board_in = nullptr)
        : board(board_in), lora_board(lora_board_in), gps_board(gps_board_in), motion_board(motion_board_in)
    {
    }

    bool isValid() const
    {
        return board != nullptr;
    }

    BoardBase* board;
    LoraBoard* lora_board;
    GpsBoard* gps_board;
    MotionBoard* motion_board;
};

struct BoardIdentity
{
    const char* long_name = "TrailMate";
    const char* short_name = "TM";
    const char* ble_name = "trail-mate";
};

enum class StorageBusTopology : uint8_t
{
    None = 0,
    DedicatedSpi,
    SharedDisplaySpi,
    Sdmmc,
};

struct BoardStorageCapabilities
{
    StorageBusTopology topology = StorageBusTopology::None;

    constexpr bool requiresDisplayTransactionGate() const
    {
        return topology == StorageBusTopology::SharedDisplaySpi;
    }
};

void initializeBoard(bool waking_from_sleep);
void initializeBoardDisplayHardware(bool waking_from_sleep);
void initializeBoardServices(bool waking_from_sleep);
void initializeDisplay();
bool initializeStorage();
bool tryResolveAppContextInitHandles(AppContextInitHandles* out_handles);
AppContextInitHandles resolveAppContextInitHandles();
bool lockDisplay(uint32_t timeout_ms);
void unlockDisplay();
bool syncSystemTimeFromBoardRtc();
bool applySystemTimeAndSyncBoardRtc(std::time_t epoch_seconds, const char* source,
                                    sys::EpochSource provenance = sys::EpochSource::None);
BoardIdentity defaultIdentity();
BoardStorageCapabilities storageCapabilities();
bool storageStartupGateSatisfied();

} // namespace platform::esp::boards
