#pragma once
namespace platform::esp::arduino_common::storage
{
inline bool external_owner = false;
inline uint32_t media_session = 1;
inline uint32_t sd_media_session() { return media_session; }
inline bool sd_external_block_owner_active() { return external_owner; }
} // namespace platform::esp::arduino_common::storage
