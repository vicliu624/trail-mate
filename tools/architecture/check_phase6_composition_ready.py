#!/usr/bin/env python3
from pathlib import Path
import json
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
BASELINE_PATH = ROOT / "tools/architecture/phase6_composition_legacy_baseline.json"


def exists(path: str) -> bool:
    return (ROOT / path).exists()


def read_text(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8", errors="ignore")


def strip_cpp_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)
    return re.sub(r"//.*", "", text)


def fail(message: str) -> int:
    print(f"[phase6-composition-ready] FAIL: {message}")
    return 1


def note(message: str) -> None:
    print(f"[phase6-composition-ready] baseline: {message}")


def iter_code_files(*roots: Path):
    for root in roots:
        if not root.exists():
            continue
        for path in root.rglob("*"):
            if path.is_file() and path.suffix in {".h", ".hpp", ".cpp", ".cc", ".cxx"}:
                yield path


def check_required_files() -> int:
    required = [
        "docs/specification/PRODUCT_COMPOSITION_ARCHITECTURE_SPEC.md",
        "docs/audits/PRODUCT_COMPOSITION_BOUNDARY_AUDIT.md",
        "docs/audits/APPCONTEXT_LEGACY_BRIDGE_AUDIT.md",
        "docs/audits/ESP_LVGL_COMPOSITION_BRIDGE_AUDIT.md",
        "docs/audits/PHASE6_COMPOSITION_CONFORMANCE_MATRIX.md",
        "docs/audits/PHASE6_COMPOSITION_READINESS_REPORT.md",
        "modules/product_composition/include/product_composition/app_services_bundle.h",
        "modules/product_composition/include/product_composition/presentation_bundle.h",
        "modules/product_composition/include/product_composition/target_app_shell.h",
        "modules/product_composition/include/product_composition/composition_status.h",
        "modules/product_composition/tests/test_presentation_bundle_shape.cpp",
        "apps/linux_lvgl/CMakeLists.txt",
        "cmake/TrailMateLinuxSources.cmake",
        "apps/linux_sim_shell/CMakeLists.txt",
        "apps/linux_uconsole_gtk/CMakeLists.txt",
        "tools/architecture/check_phase6_composition_ready.py",
        "tools/architecture/phase6_composition_legacy_baseline.json",
    ]

    failures = 0
    for path in required:
        if not exists(path):
            failures += fail(f"missing required file: {path}")
    removed = ROOT / "legacy/app_implementations"
    if removed.is_dir() and any(iter_code_files(removed)):
        failures += fail("retired application implementations must not be restored")
    return failures


def check_specification_language() -> int:
    docs = {
        "docs/specification/PRODUCT_COMPOSITION_ARCHITECTURE_SPEC.md": [
            "CompositionRoot wires",
            "Target chooses.",
            "Board describes.",
            "Platform adapts.",
            "Runtime schedules",
            "PresentationModel projects",
            "Renderer draws",
            "A composition root must not",
            "Existing `AppContext` is a legacy service locator",
            "No renderer may create app services",
        ],
        "docs/audits/PRODUCT_COMPOSITION_BOUNDARY_AUDIT.md": [
            "Object Graph Inventory",
            "Linux simulator",
            "uConsole",
            "ESP LVGL",
            "LegacyAppContextBridge",
        ],
        "docs/audits/APPCONTEXT_LEGACY_BRIDGE_AUDIT.md": [
            "legacy service locator",
            "Forbidden New Use",
            "New code must not",
            "AppServicesBundle",
            "PresentationBundle",
        ],
        "docs/audits/ESP_LVGL_COMPOSITION_BRIDGE_AUDIT.md": [
            "does not split the ESP boot chain yet",
            "LegacyAppContextBridge",
            "New ESP code must not",
            "Phase 6 Acceptance",
        ],
        "docs/audits/PHASE6_COMPOSITION_CONFORMANCE_MATRIX.md": [
            "Phase 6-ready does not mean all global state",
            "ready-with-legacy",
            "No area may remain blocked",
        ],
        "docs/audits/PHASE6_COMPOSITION_READINESS_REPORT.md": [
            "Phase 6 is ready to close",
            "This decision does not mean every target startup path is fully clean",
            "CompositionRoot wires",
            "Phase 6 composition checker exists and passes",
            "`AppContext` is compatibility-only",
        ],
    }

    failures = 0
    for path, tokens in docs.items():
        if not exists(path):
            continue
        text = read_text(path)
        for token in tokens:
            if token not in text:
                failures += fail(f"{path} missing composition token: {token}")
    return failures


def check_product_composition_contracts_are_pure() -> int:
    forbidden_tokens = [
        "lvgl.h",
        "gtk",
        "platform/",
        "platform\\",
        "app/app_facade",
        "app_facade_access",
        "app_context",
        "AppContext::",
        "Arduino.h",
        "Preferences",
        "RadioLib",
        "sqlite3",
        "MapTileCache",
    ]

    failures = 0
    root = ROOT / "modules/product_composition/include/product_composition"
    for path in iter_code_files(root):
        text = strip_cpp_comments(path.read_text(encoding="utf-8", errors="ignore"))
        for token in forbidden_tokens:
            if token in text:
                failures += fail(
                    f"{path.relative_to(ROOT)} contains forbidden contract token {token}"
                )
    return failures


def check_bundles_are_explicit_not_locators() -> int:
    failures = 0

    app_bundle = "modules/product_composition/include/product_composition/app_services_bundle.h"
    if exists(app_bundle):
        text = strip_cpp_comments(read_text(app_bundle))
        for token in ["ChatService", "ContactService", "chat =", "contacts ="]:
            if token not in text:
                failures += fail(f"AppServicesBundle missing explicit field token: {token}")
        for token in ["get<", "template", "unordered_map", "std::map", "void*"]:
            if token in text:
                failures += fail(f"AppServicesBundle looks like a service locator: {token}")

    presentation_bundle = (
        "modules/product_composition/include/product_composition/presentation_bundle.h"
    )
    if exists(presentation_bundle):
        text = strip_cpp_comments(read_text(presentation_bundle))
        for token in ["PresentationWorkspace", "workspace", "hasInteractivePresentation"]:
            if token not in text:
                failures += fail(f"PresentationBundle missing graph token: {token}")
        for token in [
            "new ",
            "make_unique",
            "Legacy",
            "Source",
            "Sink",
            "ChatService",
            "MapTileCache",
        ]:
            if token in text:
                failures += fail(f"PresentationBundle constructs or imports dependencies: {token}")

    shell_contract = "modules/product_composition/include/product_composition/target_app_shell.h"
    if exists(shell_contract):
        text = strip_cpp_comments(read_text(shell_contract))
        for token in ["initialize()", "tick()", "shutdown()"]:
            if token not in text:
                failures += fail(f"ITargetAppShell missing lifecycle token: {token}")

    return failures


def check_ui_presentation_does_not_import_composition() -> int:
    failures = 0
    roots = [
        ROOT / "modules/ui_presentation/include",
        ROOT / "modules/ui_presentation/src",
    ]
    forbidden_tokens = [
        "product_composition/",
        "AppServicesBundle",
        "PresentationBundle",
        "CompositionRoot",
        "ITargetAppShell",
    ]
    for path in iter_code_files(*roots):
        text = strip_cpp_comments(path.read_text(encoding="utf-8", errors="ignore"))
        for token in forbidden_tokens:
            if token in text:
                failures += fail(
                    f"{path.relative_to(ROOT)} imports product composition token {token}"
                )
    return failures


def check_wiring(path, required, forbidden=()) -> int:
    if not exists(path):
        return fail(f"missing composition entry: {path}")
    text = read_text(path)
    if path.endswith((".cmake", "CMakeLists.txt")):
        text = re.sub(r"#[^\n]*", "", text)
        forbidden = (*forbidden, "legacy/app_implementations/")
    else:
        text = strip_cpp_comments(text)
    failures = 0
    for token in required:
        if token not in text:
            failures += fail(f"{path} missing composition wiring: {token}")
    for token in forbidden:
        if token in text:
            failures += fail(f"{path} contains forbidden composition dependency: {token}")
    return failures


def check_shell_bindings(app, stem, shell) -> int:
    # The shell probes own the menu and binding registry. Runtime services
    # and live workspace adapters are checked separately at their real owners.
    root = f"apps/{app}"
    probe = f"{stem}_runtime_entry_adoption_probe"
    failures = check_wiring(f"{root}/CMakeLists.txt", (
        f"{stem}_app_shell.cpp", f"{probe}.cpp", f"tests/{probe}_smoke.cpp",
        f"add_test(NAME trailmate_{probe}_smoke",
    ))
    forbidden = ("AppContext", "appFacade", "LinuxAppServices", "MapTileCache",
                 "platform/ui/gps_runtime.h", "lvgl.h", "gtk/gtk.h", "gtk_init")
    failures += check_wiring(f"{root}/src/{probe}.h", (
        "MenuModel menu_", "ScreenBindingRegistry screen_bindings_",
        "PresentationBundle presentation_",
    ), forbidden)
    failures += check_wiring(f"{root}/src/{probe}.cpp", (
        f"const {shell}& shell", "shell.validate()", "buildMenuForUxPack(shell.activeUxPackId(), menu_)",
        "buildBindingsForMenu(menu_, screen_bindings_)", "presentation_.ux_menu = &menu_",
        "presentation_.screen_bindings = &screen_bindings_", "adoption_.load(presentation_)",
    ), forbidden)
    failures += check_wiring(f"{root}/tests/{probe}_smoke.cpp", (
        "probe.load(shell)", "probe.ready()", "probe.menuCount() > 0",
        "probe.screenCount() > 0", "route.valid",
    ))
    return failures


def check_linux_sim_root_shape() -> int:
    failures = check_shell_bindings("linux_sim_shell", "linux_sim", "LinuxSimAppShell")
    failures += check_wiring("modules/product_composition/tests/test_presentation_bundle_shape.cpp", (
        "hasChatServices", "hasInteractivePresentation", "workspace.hasChat()",
        "hasUxMenu", "hasScreenBindings",
    ))
    failures += check_wiring("apps/linux_lvgl/CMakeLists.txt", (
        "trailmate_add_linux_ui_shell(", "add_executable(trailmate-linux src/main.cpp)",
    ))
    failures += check_wiring("apps/linux_lvgl/src/main.cpp", (
        "facade.initialize()", "facade.updateCoreServices()", "facade.tickEventRuntime()",
    ))
    owners = {
        "components/air_status_footer.cpp": ("DeviceStatusModel", "runtime_device_status_source()"),
        "menu/dashboard/dashboard_gps_widget.cpp": ("GpsStatusModel", "runtime_gps_status_source()"),
        "menu/dashboard/dashboard_mesh_widget.cpp": ("MeshStatusModel", "runtime_mesh_status_source()"),
        "screens/settings/settings_page_components.cpp": ("SettingsModel", "runtime_settings_source()", "runtime_settings_action_sink()"),
        "screens/chat/chat_page_runtime.cpp": ("ChatWorkspaceModel", "ChatPresentationSource", "RuntimeChatActionSink",
                                              "TeamChatPresentationSource", "TeamChatActionSink", "ChatTeamWorkflow::provider("),
        "screens/gps/gps_page_runtime.cpp": ("MapWorkspaceModel", "RuntimeMapWorkspaceSource", "RuntimeMapActionSink"),
    }
    failures += check_wiring("cmake/TrailMateLinuxSources.cmake", (
        "app/linux_app_services.cpp", "app/linux_app_facade.cpp", "ui/shell_ui_runner.cpp",
        *(f"ui/{owner}" for owner in owners),
    ))
    failures += check_wiring("platform/linux/common/src/ui/shell_ui_runner.cpp", (
        "app_facade_.initialize()", "impl_->startup.begin()", "app_facade_.updateCoreServices()",
    ))
    failures += check_wiring("platform/linux/common/src/app/linux_app_facade.cpp", (
        "services_.initialize()", "bindAppFacade(*this)", "services_.getChatService()", "services_.getContactService()",
    ))
    for path, tokens in owners.items():
        failures += check_wiring(f"modules/ui_shared/src/ui/{path}", tokens)
    return failures


def check_uconsole_root_shape() -> int:
    failures = check_shell_bindings("linux_uconsole_gtk", "linux_uconsole_gtk", "LinuxUConsoleGtkAppShell")
    root = "apps/linux_uconsole_gtk"
    failures += check_wiring(f"{root}/CMakeLists.txt", (
        "add_library(trailmate_uconsole_runtime_models", "trailmate_uconsole_linux_common",
        "uconsole_desktop_shell.cpp", "uconsole_chat_workspace_model.cpp", "uconsole_map_workspace_model.cpp",
        "add_test(NAME trailmate_uconsole_chat_workspace_smoke", "add_test(NAME trailmate_uconsole_map_workspace_smoke",
    ))
    failures += check_wiring("platform/linux/uconsole/src/uconsole_desktop_shell.cpp", (
        "LinuxAppServices services_", "services_.initialize()", "services_.tick()", "services_.shutdown()",
        "dashboard_model_(services_)", "chat_model_(services_)", "map_model_(services_)",
        "chat_model_.snapshot(", "map_model_.snapshot(",
    ), ("AppContext", "appFacade", "MapTileCache", "new ChatService", "new ContactService"))
    for workspace in ("chat", "map"):
        model = f"UConsole{workspace.title()}WorkspaceModel"
        failures += check_wiring(f"platform/linux/uconsole/src/uconsole_{workspace}_workspace_model.cpp", (
            f"{model}::snapshot(", "services_.contacts()",
        ), ("gtk/gtk.h", "lvgl.h", "AppContext", "appFacade"))
        failures += check_wiring(f"{root}/tests/uconsole_{workspace}_workspace_smoke.cpp", (
            f"{model} model(services)", "model.snapshot(",
        ))
    return failures


def check_baseline() -> int:
    if not BASELINE_PATH.exists():
        return fail("missing phase6 composition legacy baseline")

    try:
        data = json.loads(BASELINE_PATH.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        return fail(f"invalid phase6 baseline JSON: {exc}")

    surfaces = data.get("known_legacy_composition_surfaces", [])
    failures = 0
    if not surfaces:
        failures += fail("phase6 baseline has no known legacy composition surfaces")

    required_ids = {
        "esp-pio-app-context",
        "esp-pio-runtime-access",
        "esp-idf-app-facade-runtime",
        "global-app-facade-access",
        "chat-page-runtime-presentation-bridge",
        "gps-page-runtime-presentation-bridge",
        "dashboard-status-widget-bridge",
        "uconsole-desktop-shell-legacy",
    }
    seen = {item.get("id") for item in surfaces}
    if seen != required_ids or len(surfaces) != len(required_ids):
        failures += fail("legacy surface IDs must be unique and match the reviewed set")
    for required in sorted(required_ids):
        if required not in seen:
            failures += fail(f"phase6 baseline missing legacy surface id: {required}")

    for item in surfaces:
        path = item.get("path", "")
        if not path:
            failures += fail(f"baseline item {item.get('id', '<unknown>')} missing path")
            continue
        if not exists(path):
            failures += fail(f"baseline path does not exist: {path}")
        else:
            text = strip_cpp_comments(read_text(path))
            if not item.get("allowed_tokens"):
                failures += fail(f"baseline path has no ownership evidence: {path}")
            for token in item.get("allowed_tokens", []):
                if token not in text:
                    failures += fail(f"stale baseline ownership token in {path}: {token}")
        if not item.get("reason"):
            failures += fail(f"baseline item {item.get('id', path)} missing reason")

    if failures == 0:
        note(f"{len(surfaces)} known legacy composition surface(s)")
    return failures


def main() -> int:
    failures = 0
    failures += check_required_files()
    failures += check_specification_language()
    failures += check_product_composition_contracts_are_pure()
    failures += check_bundles_are_explicit_not_locators()
    failures += check_ui_presentation_does_not_import_composition()
    failures += check_linux_sim_root_shape()
    failures += check_uconsole_root_shape()
    failures += check_baseline()

    if failures == 0:
        print("[phase6-composition-ready] OK")
        return 0

    print(f"[phase6-composition-ready] {failures} failure(s)")
    return 1


if __name__ == "__main__":
    sys.exit(main())
