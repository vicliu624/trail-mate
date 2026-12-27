import hashlib
import json
from pathlib import Path
import sys

root, build = map(Path, sys.argv[1:])
ui_path = root / 'modules/ui_shared/src/ui/screens/contacts/contacts_page_components.cpp'
bindings_path = root / 'modules/ui_shared/include/ui/presentation_sources/runtime_contacts_commands.h'
service_path = root / 'platform/linux/common/src/app/linux_app_services.cpp'
ui, service = ui_path.read_text(encoding='utf-8'), service_path.read_text(encoding='utf-8')
save_start = ui.index('static void on_reticulum_group_save_clicked(lv_event_t* /*e*/)')
save_end = ui.index('static void on_reticulum_group_cancel_clicked(', save_start)
delete_start = ui.index('static void on_del_confirm_clicked(lv_event_t* /*e*/)', save_end)
delete_end = ui.index('    uint8_t removed_address[', delete_start)
# Exercise the same facade overloads as the UI. The host supplies configFacade
# but does not link the device GPS and Team services used by the other commands.
bindings = bindings_path.read_text(encoding='utf-8')
first = bindings.index('[[gnu::always_inline]] inline GroupCommandResult saveContactGroup(')
last = bindings.index('} // namespace ui::presentation_sources', first)
ui_fragment = ('namespace ui::presentation_sources {\n' + bindings[first:last] + '}\n'
               + ui[save_start:save_end] + ui[delete_start:delete_end] + '}\n')
(build / 'group_ui.inc').write_text(ui_fragment, encoding='utf-8')
parts = []
for start, end in (
    ('constexpr const char* kConfigNamespace =', 'constexpr ::chat::NodeId kDemoAlphaNodeId'),
    ('bool is_supported_protocol(', 'bool raw_lora_enabled_for_mode('),
    ('::app::AppConfigEdit LinuxAppServices::beginConfigEdit()', 'void LinuxAppServices::saveConfig()'),
    ('void LinuxAppServices::saveConfig(::app::AppConfigChangeSet changes)', 'bool LinuxAppServices::prepareSettingsFactoryReset()'),
    ('void LinuxAppServices::commitConfigEdit(', 'void LinuxAppServices::applyMeshConfig()'),
    ('bool LinuxAppServices::loadPersistedConfig()', 'void LinuxAppServices::seedDefaultIdentity()'),
):
    first = service.index(start)
    parts.append(service[first:service.index(end, first)])
service_fragment = '\n'.join(parts)
(build / 'group_services.inc').write_text(service_fragment, encoding='utf-8')
first = service.index('LinuxAppServices::SettingsImportResult LinuxAppServices::importSettingsDocument(')
last = service.index('    auto plan = LinuxTmsImport::prepare(', first)
admission = service[first:last] + '    return Result::RestartPending;\n}\n'
first = service.index('bool LinuxAppServices::prepareSettingsFactoryReset()')
last = service.index('    // The legacy Linux backend stores', first)
admission += service[first:last] + '    return true;\n}\n'
(build / 'group_admission.inc').write_text(admission, encoding='utf-8')
names = [ui_path, bindings_path, service_path, Path(__file__), Path(__file__).with_name('group_lifecycle.cpp'), Path(__file__).with_name('CMakeLists.txt')]
names += [root / name for name in (
    'modules/ui_shared/include/ui/presentation_sources/contacts_group_commands.h',
    'modules/core_sys/include/app/app_config_edit.h', 'modules/core_sys/include/app/config_persistence_runtime.h',
    'modules/core_sys/include/app/app_config.h', 'modules/core_sys/include/platform/ui/reticulum_group_keys.h',
    'modules/core_sys/include/platform/ui/reticulum_group_edit.h',
    'platform/linux/common/include/app/linux_app_config_blob.h',
    'platform/linux/common/src/platform/ui/settings_store.cpp', 'platform/linux/common/src/platform/linux/runtime_paths.cpp')]
names += [Path(__file__).with_name('sqlite_fault_port.cpp')]
names += [Path(__file__).with_name(name) for name in ('run.py', 'edit_contract.cpp')]
manifest = {'source_sha256': {name.relative_to(root).as_posix(): hashlib.sha256(name.read_bytes()).hexdigest() for name in names},
    'generated_sha256': {'ui': hashlib.sha256(ui_fragment.encode()).hexdigest(),
                         'services': hashlib.sha256(service_fragment.encode()).hexdigest(),
                         'admission': hashlib.sha256(admission.encode()).hexdigest()}}
(build / 'generation_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
