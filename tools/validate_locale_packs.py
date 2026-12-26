from __future__ import annotations

import argparse
import json
import re
import sys
from collections import Counter
from pathlib import Path


PRINTF_RE = re.compile(r"%[-+ #0]*(?:\*|\d+)?(?:\.(?:\*|\d+))?(?:hh|h|ll|l|z|t|j)?[diuoxXfFeEgGaAcspn%]")
ESCAPE_RE = re.compile(r"\\[ntr\\]")

ALLOWED_ENGLISH_EQUIVALENTS = {
    "APRS",
    "APRS-IS",
    "%d%%",
    "%s  %s",
    "%s -",
    "Bluetooth",
    "CAD",
    "GNSS",
    "GPS",
    "HDOP",
    "ID: !%06lx",
    "ID: !%08lX",
    "ID: !%08lx",
    "ID: -",
    "Mic-E",
    "PKI: -",
    "RSSI %.0f dBm",
    "RSSI -92 dBm",
    "RSSI: %.0f dBm",
    "RSSI: -",
    "RNode Bridge",
    "RX",
    "SF: %u",
    "SNR +%d",
    "SNR +12",
    "SNR %.0f",
    "SNR %.1f",
    "SNR -",
    "SSID",
    "TX",
    "English",
}

REAL_IME_BACKENDS = {
    "builtin-pinyin": {"zh-hans-pinyin"},
    "builtin-keyboard-layout": {"ru-cyrillic-keyboard"},
}

REAL_IME_LAYOUTS = {
    "ru-cyrillic-keyboard": "ru-cyrillic",
}

CJK_REQUIRED_PUNCTUATION_PATH = Path("common/cjk-punctuation.txt")
CJK_REQUIRED_PUNCTUATION_BUILD_REF = "packs/common/cjk-punctuation.txt"
CJK_PRIMARY_FONT_PACKS = (
    ("zh-Hans/fonts/zh-hans-core", False),
    ("zh-Hans/fonts/tdeckpro-zh-hans-core", False),
    ("zh-Hant/fonts/zh-hant-cjk", True),
    ("ja/fonts/ja-cjk", True),
    ("ko/fonts/ko-cjk", True),
)


def parse_key_value_file(path: Path) -> dict[str, str]:
    data: dict[str, str] = {}
    for raw_line in path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or line.startswith(";") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        data[key.strip().lower()] = value.strip()
    return data


def split_csv(value: str | None) -> list[str]:
    if not value:
        return []
    return [item.strip() for item in value.split(",") if item.strip()]


def parse_tsv(path: Path) -> tuple[dict[str, str], list[str], list[str]]:
    rows: dict[str, str] = {}
    order: list[str] = []
    malformed: list[str] = []
    for line_no, raw_line in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
        if not raw_line.strip() or raw_line.startswith("#"):
            continue
        if "\t" not in raw_line:
            malformed.append(f"{path}:{line_no}: missing tab")
            continue
        key, value = raw_line.split("\t", 1)
        order.append(key)
        rows[key] = value
    return rows, order, malformed


def placeholders(text: str) -> Counter[str]:
    return Counter(PRINTF_RE.findall(text) + ESCAPE_RE.findall(text))


def discover_locale_files(pack_root: Path) -> list[Path]:
    return sorted(pack_root.glob("*/locales/*/strings.tsv"))


def canonical_key_order(pack_root: Path) -> list[str]:
    preferred = pack_root / "zh-Hans" / "locales" / "zh-Hans" / "strings.tsv"
    if preferred.is_file():
        _rows, order, _malformed = parse_tsv(preferred)
        return order

    order: list[str] = []
    seen: set[str] = set()
    for strings_path in discover_locale_files(pack_root):
        _rows, local_order, _malformed = parse_tsv(strings_path)
        for key in local_order:
            if key not in seen:
                seen.add(key)
                order.append(key)
    return order


def validate_strings(pack_root: Path) -> list[str]:
    errors: list[str] = []
    canonical = canonical_key_order(pack_root)
    canonical_set = set(canonical)
    if not canonical:
        return [f"{pack_root}: no locale strings found"]

    for strings_path in discover_locale_files(pack_root):
        rows, order, malformed = parse_tsv(strings_path)
        errors.extend(malformed)

        duplicates = [key for key, count in Counter(order).items() if count > 1]
        missing = [key for key in canonical if key not in rows]
        extra = [key for key in order if key not in canonical_set]
        empty = [key for key, value in rows.items() if not value.strip()]
        placeholder_bad = [
            key for key, value in rows.items() if placeholders(key) != placeholders(value)
        ]

        manifest = parse_key_value_file(strings_path.parent / "manifest.ini")
        status = manifest.get("translation_status", "release").lower()
        english_fallback = [
            key
            for key, value in rows.items()
            if value.strip() == key.strip()
            and key not in ALLOWED_ENGLISH_EQUIVALENTS
            and re.search(r"[A-Za-z]", key)
        ]

        for key in duplicates:
            errors.append(f"{strings_path}: duplicate key: {key}")
        for key in missing:
            errors.append(f"{strings_path}: missing key: {key}")
        for key in extra:
            errors.append(f"{strings_path}: key not in canonical set: {key}")
        for key in empty:
            errors.append(f"{strings_path}: empty translation: {key}")
        for key in placeholder_bad:
            errors.append(f"{strings_path}: placeholder mismatch: {key}")
        if status == "release":
            for key in english_fallback:
                errors.append(f"{strings_path}: release locale keeps English fallback: {key}")

    return errors


def read_font_chars(path: Path) -> set[str]:
    return {
        ch
        for ch in path.read_text(encoding="utf-8")
        if not ch.isspace() and ord(ch) >= 0x80
    }


def read_range_spans(path: Path) -> list[tuple[int, int]]:
    spans: list[tuple[int, int]] = []
    for token in path.read_text(encoding="utf-8").replace("\n", ",").split(","):
        item = token.strip()
        if not item:
            continue
        if "-" in item:
            start_text, end_text = item.split("-", 1)
            start = int(start_text, 16)
            end = int(end_text, 16)
        else:
            start = end = int(item, 16)
        spans.append((start, end))
    return spans


def range_spans_include(spans: list[tuple[int, int]], ch: str) -> bool:
    code = ord(ch)
    return any(start <= code <= end for start, end in spans)


def validate_cjk_required_punctuation(pack_root: Path) -> list[str]:
    errors: list[str] = []
    required_path = pack_root / CJK_REQUIRED_PUNCTUATION_PATH
    if not required_path.is_file():
        return [f"{required_path}: missing shared CJK punctuation source"]

    required_chars = read_font_chars(required_path)
    if not required_chars:
        errors.append(f"{required_path}: empty shared CJK punctuation source")

    for font_pack, requires_seed in CJK_PRIMARY_FONT_PACKS:
        font_dir = pack_root / font_pack
        build_path = font_dir / "build.ini"
        charset_path = font_dir / "charset.txt"
        ranges_path = font_dir / "ranges.txt"

        if not build_path.is_file():
            errors.append(f"{build_path}: missing build.ini")
            continue

        build = parse_key_value_file(build_path)
        extra_refs = {
            item.replace("\\", "/") for item in split_csv(build.get("extra_chars_file"))
        }
        if CJK_REQUIRED_PUNCTUATION_BUILD_REF not in extra_refs:
            errors.append(
                f"{build_path}: missing extra_chars_file={CJK_REQUIRED_PUNCTUATION_BUILD_REF}"
            )

        seed_refs = {
            item.replace("\\", "/") for item in split_csv(build.get("seed_charset_file"))
        }
        if requires_seed and "charset.txt" not in seed_refs:
            errors.append(f"{build_path}: missing seed_charset_file=charset.txt")

        if not charset_path.is_file():
            errors.append(f"{charset_path}: missing charset.txt")
            continue
        charset_chars = read_font_chars(charset_path)
        missing_charset = sorted(required_chars - charset_chars, key=ord)
        if missing_charset:
            errors.append(
                f"{charset_path}: missing shared CJK punctuation: {''.join(missing_charset)}"
            )

        if not ranges_path.is_file():
            errors.append(f"{ranges_path}: missing ranges.txt")
            continue
        range_spans = read_range_spans(ranges_path)
        missing_ranges = [
            ch for ch in sorted(required_chars, key=ord) if not range_spans_include(range_spans, ch)
        ]
        if missing_ranges:
            errors.append(
                f"{ranges_path}: missing shared CJK punctuation: {''.join(missing_ranges)}"
            )

    return errors


def validate_manifests(pack_root: Path) -> list[str]:
    errors: list[str] = []

    font_ids: set[str] = set()
    font_manifests: dict[str, tuple[Path, dict[str, str]]] = {}
    for manifest_path in sorted(pack_root.glob("*/fonts/*/manifest.ini")):
        manifest = parse_key_value_file(manifest_path)
        font_id = manifest.get("id", manifest_path.parent.name)
        font_ids.add(font_id)
        font_manifests[font_id] = (manifest_path, manifest)

    for font_id, (manifest_path, manifest) in font_manifests.items():
        targets = split_csv(manifest.get("targets"))
        if not targets:
            continue
        if targets != ["tdeck-pro"]:
            errors.append(f"{manifest_path}: unsupported targets declaration: {manifest.get('targets', '')}")
        if not font_id.startswith("tdeckpro-"):
            errors.append(f"{manifest_path}: target-specific font id must start with tdeckpro-")

        build_path = manifest_path.parent / "build.ini"
        build = parse_key_value_file(build_path) if build_path.is_file() else {}
        expected = {
            "font": "tools/fonts/unifont-17.0.05.bdf.gz",
            "size": "16",
            "bpp": "1",
            "no_compress": "true",
            "no_prefilter": "true",
            "no_kerning": "true",
        }
        for key, expected_value in expected.items():
            if build.get(key) != expected_value:
                errors.append(
                    f"{build_path}: T-Deck Pro pixel font requires {key}={expected_value}"
                )

    ime_backends: dict[str, str] = {}
    for manifest_path in sorted(pack_root.glob("*/ime/*/manifest.ini")):
        manifest = parse_key_value_file(manifest_path)
        ime_id = manifest.get("id", manifest_path.parent.name)
        backend = manifest.get("backend", "none")
        if ime_id not in REAL_IME_BACKENDS.get(backend, set()):
            errors.append(f"{manifest_path}: unsupported runtime IME backend/id: {backend}/{ime_id}")
        expected_layout = REAL_IME_LAYOUTS.get(ime_id, "")
        layout = manifest.get("layout", "")
        if expected_layout and layout != expected_layout:
            errors.append(f"{manifest_path}: expected layout={expected_layout} for IME {ime_id}")
        elif not expected_layout and layout:
            errors.append(f"{manifest_path}: unexpected layout for non-layout IME: {ime_id}")
        ime_backends[ime_id] = backend

    for manifest_path in sorted(pack_root.glob("*/locales/*/manifest.ini")):
        manifest = parse_key_value_file(manifest_path)
        locale_id = manifest.get("id", manifest_path.parent.name)
        status = manifest.get("translation_status", "")
        if not status:
            errors.append(f"{manifest_path}: missing translation_status")
        elif status.lower() not in {"release", "review", "draft"}:
            errors.append(f"{manifest_path}: invalid translation_status={status}")

        for field in ("ui_font_pack", "content_font_pack"):
            font_id = manifest.get(field, "")
            if font_id and font_id not in font_ids:
                errors.append(f"{manifest_path}: missing {field} dependency: {font_id}")

        pro_ui_font_id = manifest.get("tdeck_pro_ui_font_pack", "")
        pro_content_font_id = manifest.get("tdeck_pro_content_font_pack", pro_ui_font_id)
        pro_supplement_ids = split_csv(manifest.get("tdeck_pro_preferred_content_supplement_packs"))
        if pro_ui_font_id:
            for field, font_id in (
                ("tdeck_pro_ui_font_pack", pro_ui_font_id),
                ("tdeck_pro_content_font_pack", pro_content_font_id),
            ):
                font_entry = font_manifests.get(font_id)
                if font_entry is None:
                    errors.append(f"{manifest_path}: missing {field} dependency: {font_id}")
                elif "tdeck-pro" not in split_csv(font_entry[1].get("targets")):
                    errors.append(f"{manifest_path}: {field} must target tdeck-pro: {font_id}")
            for font_id in pro_supplement_ids:
                font_entry = font_manifests.get(font_id)
                if font_entry is None:
                    errors.append(
                        f"{manifest_path}: missing tdeck_pro_preferred_content_supplement_packs dependency: {font_id}"
                    )
                elif "tdeck-pro" not in split_csv(font_entry[1].get("targets")):
                    errors.append(
                        f"{manifest_path}: T-Deck Pro supplement must target tdeck-pro: {font_id}"
                    )

        ime_id = manifest.get("ime_pack", "")
        if ime_id:
            backend = ime_backends.get(ime_id)
            if backend is None:
                errors.append(f"{manifest_path}: missing ime_pack dependency: {ime_id}")
            elif ime_id not in REAL_IME_BACKENDS.get(backend, set()):
                errors.append(f"{manifest_path}: locale {locale_id} depends on unsupported IME: {ime_id}")

        if manifest.get("direction", "ltr") == "rtl" and locale_id != "ar":
            errors.append(f"{manifest_path}: unexpected rtl direction for locale {locale_id}")

    return errors


CPP_TOKEN_RE = re.compile(
    r'(?P<raw>(?:u8|u|U|L)?R"(?P<delimiter>[^\s()\\]{0,16})\(.*?\)(?P=delimiter)")'
    r'|(?P<string>(?:u8|u|U|L)?"(?:\\.|[^"\\])*")'
    r"|(?P<char>'(?:\\.|[^'\\])*')"
    r'|(?P<comment>//[^\n]*|/\*.*?\*/)', re.S)
CPP_TRANSLATION_CALL_RE = re.compile(
    r'\b(?P<name>tr|i18n::format|set_label_text|set_content_label_text|set_label_text_fmt)\s*\(')
CPP_SCREEN_LABEL_RE = re.compile(
    r'\b(?:out|registry)\.add\s*\(\s*\{\s*(?:\w+::)*ScreenId::\w+\s*,')


def translated_cpp_literals(text: str, extra_calls: dict[str, int] | None = None) -> list[tuple[str, int]]:
    """Collect direct UTF-8 translation literals, preserving source line offsets."""
    blank = lambda value: re.sub(r'[^\n]', ' ', value)
    masked = CPP_TOKEN_RE.sub(lambda match: blank(match[0]), text)
    comments_removed = CPP_TOKEN_RE.sub(
        lambda match: blank(match[0]) if match.lastgroup == 'comment' else match[0], text)
    result = []
    calls = [(call.start(), call.end(), 0 if call['name'] in ('tr', 'i18n::format') else 1)
             for call in CPP_TRANSLATION_CALL_RE.finditer(masked)]
    if extra_calls:
        extra_pattern = re.compile(r'(?<![\w:])(?P<name>' + '|'.join(re.escape(name) for name in extra_calls) + r')\s*\(')
        calls.extend((call.start(), call.end(), extra_calls[call['name']])
                     for call in extra_pattern.finditer(masked))
    calls.extend((entry.start(), entry.end(), 0) for entry in CPP_SCREEN_LABEL_RE.finditer(masked))
    for offset, start, argument in sorted(calls):
        depth, current = 0, 0
        for position in range(start, len(masked)):
            character = masked[position]
            if character in ',)}' and depth == 0:
                if current == argument:
                    expression = comments_removed[start:position]
                    parts, previous = [], 0
                    for token in CPP_TOKEN_RE.finditer(expression):
                        if expression[previous:token.start()].strip() or token.lastgroup not in ('raw', 'string'):
                            break
                        value = token[0]
                        try:
                            if token.lastgroup == 'raw':
                                parts.append(value[value.index('(') + 1:value.rindex(')')])
                            else:
                                parts.append(json.loads(value[2:] if value.startswith('u8') else value))
                        except ValueError:
                            break
                        previous = token.end()
                    else:
                        if parts and not expression[previous:].strip():
                            result.append((''.join(parts), offset))
                    break
                if character != ',':
                    break
                current += 1
                start = position + 1
            elif character in '([{':
                depth += 1
            elif character in ')]}':
                depth -= 1
    return result


def catalog_translation_literals(text: str) -> list[tuple[str, int]]:
    """Read UI columns of the generated APRS page/field catalog, not IDs."""
    literal = r'"(?:\\.|[^"\\])*"'
    prefix = re.compile(r'^\{(?P<values>' + literal + r'(?:\s*,\s*' + literal + r'){2,5})\s*[,}]')
    result = []
    for line, source in enumerate(text.splitlines(), 1):
        match = prefix.match(source)
        if not match:
            continue
        values = [json.loads(value) for value in re.findall(literal, match['values'])]
        result.append((values[1], line))
        if len(values) == 6:
            result.extend((option, line) for option in values[5].split('\n') if option)
    return result


def aprs_assigned_ui_literals(text: str) -> list[tuple[str, int]]:
    """APRS notices, static titles and delivery states are translated on render."""
    masked = CPP_TOKEN_RE.sub(lambda match: re.sub(r'[^\n]', ' ', match[0]), text)
    result = []
    for assignment in re.finditer(r'\b(?:state->notice|title|status)\s*=(?!=)(?P<value>[^;]*);', masked):
        # Titles containing station/group data are content, not whole UI keys.
        if '+' in assignment['value']:
            continue
        start, end = assignment.span('value')
        for token in CPP_TOKEN_RE.finditer(text[start:end]):
            if token.lastgroup == 'string':
                result.append((json.loads(token[0]), start + token.start()))
    return result


def metadata_ui_literals(text: str, returns_only: bool = False) -> list[tuple[str, int]]:
    """Read known UI metadata tables or literal-return descriptions."""
    masked = CPP_TOKEN_RE.sub(lambda match: re.sub(r'[^\n]', ' ', match[0]), text)
    result = []
    for token in CPP_TOKEN_RE.finditer(text):
        if token.lastgroup != 'string':
            continue
        line_start = text.rfind('\n', 0, token.start()) + 1
        if text[line_start:token.start()].lstrip().startswith('#'):
            continue
        if returns_only and not re.search(r'\breturn\s*$', masked[:token.start()]):
            continue
        result.append((json.loads(token[0]), token.start()))
    return result


def validate_ui_translation_coverage(pack_root: Path) -> list[str]:
    root = Path(__file__).resolve().parents[1]
    # Custom pack fixtures are validated independently of this checkout's UI.
    if pack_root.resolve() != (root / 'packs').resolve():
        return []
    table = pack_root / 'zh-Hans/locales/zh-Hans/strings.tsv'
    rows, _, _ = parse_tsv(table)
    escapes = {'n': '\n', 'r': '\r', 't': '\t', '\\': '\\'}
    keys = {re.sub(r'\\([nrt\\])', lambda match: escapes[match[1]], key) for key in rows}
    errors = []
    for directory in ('modules/ui_shared/src', 'modules/ui_shared/include',
                      'modules/ui_lvgl_ux_packs/src', 'modules/ui_lvgl_ux_packs/include',
                      'platform/linux/common/src/ui', 'apps/linux_cardputer_zero/src',
                      'modules/ui_aprs_runtime/src', 'modules/ui_aprs_runtime/include'):
        for path in sorted((root / directory).rglob('*')):
            if path.suffix not in ('.cpp', '.h', '.hpp'):
                continue
            source = path.read_text(encoding='utf-8')
            extra_calls = {'label': 1, 'button': 1, 'format': 0,
                           '::ui::components::bottom_bar::add_button': 1} if directory.startswith('modules/ui_aprs_runtime/') else None
            for key, offset in translated_cpp_literals(source, extra_calls):
                if re.search(r'[A-Za-z]', key) and key not in keys:
                    line = source.count('\n', 0, offset) + 1
                    errors.append(f'{path.relative_to(root)}:{line}: missing zh-Hans UI key: {key!r}')
            if directory.startswith('modules/ui_aprs_runtime/'):
                for key, offset in aprs_assigned_ui_literals(source):
                    if re.search(r'[A-Za-z]', key) and key not in keys:
                        line = source.count('\n', 0, offset) + 1
                        errors.append(f'{path.relative_to(root)}:{line}: missing zh-Hans UI key: {key!r}')
    # The generated catalog contains runtime-selected titles, field labels and
    # dropdown options; direct tr("...") scanning cannot see these call sites.
    catalog = root / 'modules/core_aprs/src/settings_catalog.inc'
    if catalog.exists():
        for key, line in catalog_translation_literals(catalog.read_text(encoding='utf-8')):
            if re.search(r'[A-Za-z]', key) and key not in keys:
                errors.append(f'{catalog.relative_to(root)}:{line}: missing zh-Hans UI key: {key!r}')
    for relative, returns_only in (
        ('third_party/aprs_weave/src/protocol/symbol_names.hpp', False),
        ('third_party/aprs_weave/src/protocol/symbols.cpp', True),
        ('modules/radio_aprs_contracts/include/radio_aprs/aprs_service.h', False),
    ):
        metadata = root / relative
        if not metadata.exists():
            continue
        source = metadata.read_text(encoding='utf-8')
        seen = set()
        for key, offset in metadata_ui_literals(source, returns_only):
            if key in seen:
                continue
            seen.add(key)
            if re.search(r'[A-Za-z]', key) and key not in keys:
                line = source.count('\n', 0, offset) + 1
                errors.append(f'{metadata.relative_to(root)}:{line}: missing zh-Hans UI key: {key!r}')
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate Trail Mate locale pack structure.")
    parser.add_argument("--pack-root", default="packs")
    args = parser.parse_args()

    pack_root = Path(args.pack_root)
    errors = (
        validate_strings(pack_root)
        + validate_manifests(pack_root)
        + validate_cjk_required_punctuation(pack_root)
        + validate_ui_translation_coverage(pack_root)
    )
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        return 1

    print("locale pack validation passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
