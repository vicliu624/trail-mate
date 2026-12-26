#include "ui_aprs_runtime/received_summary.h"
#include <cassert>
#include <cstring>
int main()
{
    using ui::aprs_runtime::receivedSummary;
    communication::Provenance source;
    source.domain = communication::IngressDomain::Radio;
    assert(receivedSummary(source, 1000, false) == "APRS RF");
    assert(receivedSummary(source, 1000) == "Received time unknown / APRS RF");
    source.boot_id = 1;
    source.observed_at_ms = 1000;
    assert(receivedSummary(source, 1000) == "Received just now / APRS RF");
    assert(receivedSummary(source, 2000) == "Received 1s ago / APRS RF");
    assert(receivedSummary(source, 61000) == "Received 1m ago / APRS RF");
    assert(receivedSummary(source, 3601000) == "Received 1h ago / APRS RF");
    assert(receivedSummary(source, 86401000) == "Received 1d ago / APRS RF");
    assert(receivedSummary(source, 999) == "Received time unknown / APRS RF");
    source.observed_at_ms = UINT32_MAX - 499;
    assert(receivedSummary(source, 500) == "Received 1s ago / APRS RF");
    source.domain = communication::IngressDomain::Internet;
    assert(receivedSummary(source, 500, false) == "APRS Internet");
    assert(receivedSummary(source, 500) == "Received 1s ago / APRS Internet");
    source.domain = communication::IngressDomain::Local;
    assert(receivedSummary(source, 500, false) == "APRS Local");
    assert(receivedSummary(source, 500) == "Received 1s ago / APRS Local");
    source.domain = communication::IngressDomain::Unknown;
    assert(receivedSummary(source, 500, false) == "APRS source unknown");
    assert(receivedSummary(source, 500) == "Received 1s ago / APRS source unknown");
    // Exercise format-key translation as well as fixed labels. This would fail
    // if the UI tried to translate an already concatenated English sentence.
    const auto translate = [](const char* key)
    {
        if (std::strcmp(key, "Received %s / %s") == 0) return "Recibido (%s) via %s";
        if (std::strcmp(key, "%us ago") == 0) return "hace %u s";
        if (std::strcmp(key, "time unknown") == 0) return "hora desconocida";
        if (std::strcmp(key, "APRS source unknown") == 0) return "origen desconocido";
        return key;
    };
    const auto format = [&](const char* key, auto... args)
    {
        const auto* pattern = translate(key);
        const auto size = std::snprintf(nullptr, 0, pattern, args...);
        assert(size >= 0);
        std::string text(static_cast<std::size_t>(size), '\0');
        std::snprintf(text.data(), text.size() + 1, pattern, args...);
        return text;
    };
    assert(receivedSummary(source, 500, true, translate, format) == "Recibido (hace 1 s) via origen desconocido");
    assert(receivedSummary(source, 500, false, translate, format) == "origen desconocido");
    source.boot_id = 0;
    assert(receivedSummary(source, 500, true, translate, format) == "Recibido (hora desconocida) via origen desconocido");
    source.domain = communication::IngressDomain::Radio;
    source.has_epoch = true;
    source.epoch_seconds = 1000;
    assert(ui::aprs_runtime::receivedEpochSummary(source, 1012, true, translate, format) == "Recibido (hace 12 s) via APRS RF");
    assert(ui::aprs_runtime::receivedEpochSummary(source, 1000 + 90ULL * 86400, true, translate, format) == "Recibido (90d ago) via APRS RF");
    assert(ui::aprs_runtime::receivedEpochSummary(source, 999, true, translate, format) == "Recibido (hora desconocida) via APRS RF");
    assert(ui::aprs_runtime::receivedEpochSummary(source, 999, false, translate, format) == "APRS RF");
    source.has_epoch = false;
    assert(ui::aprs_runtime::receivedEpochSummary(source, 1012, true, translate, format) == "Recibido (hora desconocida) via APRS RF");
    source.has_epoch = true;
    source.epoch_seconds = 0;
    assert(ui::aprs_runtime::receivedEpochSummary(source, UINT64_MAX, true, translate, format) == "Recibido (hora desconocida) via APRS RF");
}
