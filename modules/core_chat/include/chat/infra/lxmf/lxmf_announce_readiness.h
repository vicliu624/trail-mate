/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/Reticulum
 * Copyright (c) 2016-2026 Mark Qvist (Reticulum-derived portions).
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once
#include "chat/domain/reticulum_announce_state.h"
#include "platform/ui/reticulum_announce_clock_types.h"

namespace chat::lxmf::runtime
{
inline ReticulumAnnounceState announceReadiness(platform::ui::reticulum_announce_clock::NextStatus status)
{
    using Status = platform::ui::reticulum_announce_clock::NextStatus;
    switch (status)
    {
    case Status::Ready:
        return ReticulumAnnounceState::Ready;
    case Status::AwaitingTime:
        return ReticulumAnnounceState::WaitingForTime;
    case Status::StorageUnavailable:
        return ReticulumAnnounceState::StorageUnavailable;
    default:
        return ReticulumAnnounceState::NeedsRepair;
    }
}
} // namespace chat::lxmf::runtime
