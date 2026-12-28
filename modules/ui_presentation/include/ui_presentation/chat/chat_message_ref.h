#pragma once

#include "../../../../core_communication/include/communication/message.h"

namespace ui::chat
{
using ::communication::business::MessageKind;
using ::communication::business::MessageOrigin;
using ::communication::business::MessageRef;

using ::communication::business::MessageDeliveryState;
using ::communication::business::MessageFailureKind;
using ::communication::business::MessageIngressTransport;
} // namespace ui::chat
