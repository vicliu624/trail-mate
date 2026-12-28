#!/usr/bin/env python3
"""Check production communication boundaries and print a reproducible call-site inventory."""

import argparse
import re
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SCOPES = ("apps", "boards", "builds", "modules", "platform", "src", "tools/web_simulator")
SKIP = {"tests", "test", "examples", "third_party", "generated", "vendor"}
VIEWS = ("modules/ui_shared/src/ui/screens/", "modules/ui_mono/src/", "platform/linux/uconsole/src/")
OPERATIONS = {
    "tx": r"sendText(?:WithId|ToConversationDetailed)?|sendAppData|sendMessage|submit|requestSend",
    "rx": r"recordIncoming|onCommittedMessage|pollIncomingText|commitIncomingText",
    "storage": r"appendDurably|appendIncoming|saveToFs|recordOutbound|loadPageFromLatest",
    "read": r"markVisibleRead|markReadThrough|markConversationReadThrough|acknowledgeVisible|requestMarkRead",
    "position": r"currentDevice|sendPosition|sendLocation|applyNodeUpdate|e6ToE7|recordPosition|sendTrack",
    "notice": r"ChatNewMessageEvent|on_team_state_changed|IncomingNotice|onNotice|notifyIncoming",
}
BOUNDARIES = {
    "builds/linux_cmake/CMakeLists.txt": ("apps/linux_lvgl", "apps/linux_cardputer_zero", "apps/linux_uconsole_gtk", "apps/linux_sim_shell"),
    "builds/esp_idf/ESP_IDF_COMPONENT_SOURCES.cmake": ("chat_service.cpp", "chat_page_runtime.cpp", "team_service.cpp"),
    "builds/pio_nrf52/platformio.ini": ("modules/ui_mono", "modules/core_chat"),
    "cmake/TrailMateLinuxSources.cmake": ("linux_sqlite_chat_store.cpp", "chat_read_state_ledger.cpp", "chat_workspace_model.cpp", "team_chat_log_store.cpp"),
    "cmake/TrailMateLinuxAprs.cmake": ("trailmate_aprs_service", "trailmate_radio_uvk10pro", "aprs_file_store.cpp"),
    "modules/core_chat/src/usecase/chat_service.cpp": ("message_ledger_.recordIncoming(", "IncomingWriteResult::Inserted", "onCommittedMessage(message, incoming)"),
    "modules/ui_presentation/src/chat/chat_workspace_model.cpp": ("markVisibleRead(", "markReadThrough(", "selected_", "has_newer_messages"),
    "modules/ui_shared/src/ui/screens/chat/chat_page_runtime.cpp": ("Networks::bind(", "meshTextDispatch", "ProductCommunication"),
    "modules/ui_shared/src/ui/screens/chat/chat_ui_controller.cpp": ("visitConversations(", "markVisibleRead("),
    "modules/ui_shared/src/ui/screens/gps/gps_page_runtime.cpp": ("CommunicationOverlays", "ProductCommunication"),
    "modules/ui_shared/include/ui/presentation_sources/inbox_summary.h": ("ProductCommunication::forEachInbox(",),
    "modules/ui_shared/include/ui/presentation_sources/recent_inbox.h": ("ProductCommunication::forEachInbox(",),
    "modules/ui_aprs_runtime/src/chat_adapter.cpp": ("requestMarkRead(", "last.local_id"),
    "platform/linux/uconsole/src/uconsole_chat_workspace_model.cpp": ("native::open(", "native::sendText(", "read::acknowledgeVisible("),
    "modules/ui_mono/src/runtime.cpp": ("native::history(", "read::acknowledgeVisible(", "onCommittedMessage("),
    "modules/ui_mono/src/screens/screen_240x320/chat_page.cpp": ("ChatWorkspaceModel", "native::supportsTextTarget("),
    "modules/core_chat/src/infra/store/ram_store.cpp": ("markReadThrough(",),
    "platform/esp/arduino_common/src/chat/infra/store/sd_store.cpp": ("markReadThrough(",),
    "platform/nrf52/arduino_common/src/chat/infra/store/internal_fs_store.cpp": ("markReadThrough(",),
    "platform/linux/common/src/chat/linux_sqlite_chat_store.cpp": ("markReadThrough(",),
    "modules/core_chat/include/chat/ports/i_chat_store.h": ("markReadThrough(",),
    "apps/linux_sim_shell/CMakeLists.txt": ("test_communication_workflows.cpp", "test_chat_workspace_model.cpp"),
}
CALL = re.compile(r"\b(" + "|".join(OPERATIONS.values()) + r")\s*\(")
CATEGORY = {key: re.compile(value) for key, value in OPERATIONS.items()}
COMMENTS = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)
VIEW_BYPASS = re.compile(r"(?:->|\.)\s*(?:sendTextWithId|sendTextToConversationDetailed|getRecentMessages|markConversationRead|setUnread|recordIncomingText)\s*\(")
OLD_OBSERVER = re.compile(r"\b(?:addIncomingTextObserver|removeIncomingTextObserver|IncomingTextObserver|onIncomingMessage)\b")


def production_files():
    for folder in SCOPES:
        for path in sorted((ROOT / folder).rglob("*")):
            if path.suffix not in {".h", ".hpp", ".cpp", ".cc", ".c", ".ino"}:
                continue
            rel = path.relative_to(ROOT)
            if set(rel.parts) & SKIP or path.name.startswith("test_"):
                continue
            yield rel.as_posix(), path


def validate(rel, code):
    if rel.startswith(VIEWS) and VIEW_BYPASS.search(code):
        yield f"{rel} bypasses the shared history, send or read operation"
    if OLD_OBSERVER.search(code):
        yield f"{rel} reintroduces a parallel incoming text subscription"
    if rel.endswith("/chat_action_sink.h") and re.search(r"\bmarkRead\s*\(", code):
        yield f"{rel} permits acknowledgement without a visible row"
    if rel.endswith("/chat_page_runtime.cpp") and re.search(r"s_providers\[\d+\]", code):
        yield f"{rel} binds providers by fixed index"
    if rel.endswith("/incoming_notice_selection.h") and "radio_target" in code:
        yield f"{rel} remaps a notification outside the originating adapter"


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("--inventory", action="store_true", help="Print matching definitions and call sites as TSV")
    args = cli.parse_args()
    errors = []
    for name, expected in BOUNDARIES.items():
        path = ROOT / name
        if not path.is_file():
            errors.append(f"missing production boundary {name}")
            continue
        text = path.read_text(encoding="utf-8")
        for token in expected:
            if token not in text:
                errors.append(f"{name} missing {token}")

    counts = Counter()
    for rel, path in production_files():
        raw = path.read_text(encoding="utf-8", errors="replace")
        if not (CALL.search(raw) or OLD_OBSERVER.search(raw) or VIEW_BYPASS.search(raw)
                or rel.endswith(("/chat_action_sink.h", "/incoming_notice_selection.h", "/chat_page_runtime.cpp"))):
            continue
        code = COMMENTS.sub(lambda match: "\n" * match[0].count("\n"), raw)
        errors.extend(validate(rel, code))
        for match in CALL.finditer(code):
            operation = match[1]
            category = next(name for name, regex in CATEGORY.items() if regex.fullmatch(operation))
            counts[category] += 1
            if args.inventory:
                print(category, rel, 1 + code.count("\n", 0, match.start()), operation, sep="\t")
    for error in errors:
        print(f"[communication] FAIL {error}")
    if not args.inventory:
        print("[communication]", dict(counts))
    return int(bool(errors))


if __name__ == "__main__":
    raise SystemExit(main())
