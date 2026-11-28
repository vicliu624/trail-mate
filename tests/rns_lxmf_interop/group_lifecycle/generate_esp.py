import hashlib
import json
from pathlib import Path
import sys

root, build = map(Path, sys.argv[1:])
provider = root / 'platform/esp/common/include/platform/esp/common/settings_store_impl.h'
context = root / 'platform/esp/arduino_common/src/app_context.cpp'
store = root / 'platform/esp/arduino_common/src/app_config_store.cpp'
tms = root / 'platform/esp/arduino_common/src/app_config_sd_tms_runtime.cpp'
reset = root / 'platform/esp/arduino_common/src/platform_ui_settings_reset_runtime.cpp'
reset_ui = root / 'modules/ui_shared/src/ui/screens/settings/settings_page_components.cpp'


def extract(path, signature, offset=0):
    source = path.read_text(encoding='utf-8')
    first = source.index(signature, offset)
    pos = source.index('{', first) + 1
    depth = 1
    while depth:
        depth += (source[pos] == '{') - (source[pos] == '}')
        pos += 1
    return source[first:pos] + '\n'


generated = {
    'esp_helpers.inc': ''.join(extract(provider, signature) for signature in
        ('inline bool open_namespace(', 'inline bool commit_and_close(', 'inline bool erase_key_if_present(')),
    'esp_provider.inc': extract(provider, 'bool put_blob(') + extract(provider, 'BlobReadResult read_blob_into(') +
                        extract(provider, 'ClearResult clear_namespace_checked('),
    'esp_context.inc': extract(context, 'bool AppContext::preloadConfig()') +
                       extract(context, 'bool AppContext::persistConfigEdit('),
    'esp_import.inc': ''.join(extract(tms, signature) for signature in
        ('bool webConfigurationRestartPending()', 'void scheduleWebManagementRestart()',
         'bool restoreWorkingConfig()', 'bool commitWebWorkingCandidate()')),
    'esp_reset_working.inc': ''.join(extract(tms, signature) for signature in
        ('bool reset_pending()', 'bool set_reset_pending(', 'bool resetWorkingConfig()')),
    'esp_sync.inc': extract(tms, 'bool syncWorkingConfig(const AppConfig& config)'),
    'esp_reset_ui.inc': extract(reset_ui, 'static bool perform_factory_reset()'),
    'esp_reset.inc': reset.read_text(encoding='utf-8')[reset.read_text(encoding='utf-8').index('namespace\n{'):],
}
source = store.read_text(encoding='utf-8')
start = source.index('namespace\n{', source.index('namespace app'))
end = source.index('} // namespace', start) + len('} // namespace')
generated['esp_store.inc'] = source[start:end] + '\n' + ''.join(extract(store, signature, end) for signature in (
    'bool loadAppConfigFromPreferences(AppConfig& config,',
    'bool saveAppConfigToPreferences(const AppConfig& config,',
    'bool loadAppConfig(AppConfig& config)',
    'bool saveAppConfig(const AppConfig& config, AppConfigChangeSet changes)'))
for name, contents in generated.items():
    (build / name).write_text(contents, encoding='utf-8')
paths = [provider, context, store, tms, reset, reset_ui, Path(__file__), Path(__file__).with_name('esp_provider.cpp')]
paths += [root / name for name in (
    'modules/core_sys/include/platform/ui/reticulum_group_edit.h',
    'modules/core_sys/include/platform/ui/reticulum_group_keys.h',
    'modules/core_sys/include/app/app_config_edit.h',
    'modules/core_sys/include/app/app_config.h',
    'modules/core_sys/include/platform/ui/settings_store.h',
    'modules/core_sys/include/platform/ui/reticulum_group_metadata.h',
    'modules/core_sys/include/platform/ui/settings_reset_policy.h',
    'modules/core_sys/include/platform/ui/settings_reset_runtime.h',
)]
paths += [Path(__file__).with_name('typed_preferences.h')]
manifest = {'source_sha256': {path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest() for path in paths},
            'generated_sha256': {name: hashlib.sha256(contents.encode()).hexdigest() for name, contents in generated.items()}}
(build / 'esp_generation_manifest.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
