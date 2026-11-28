"""Freeze exact Team-only controller branches for the narrow notice-queue test."""
import hashlib
import json
from pathlib import Path
import re
import sys

source_path = Path(sys.argv[1])
output = Path(sys.argv[2])
source = source_path.read_text(encoding="utf-8")
tokens = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', re.S)
masked = tokens.sub(lambda match: re.sub(r"[^\n]", " ", match[0]), source)


def close_brace(start):
    depth = 0
    for offset in range(start, len(masked)):
        depth += (masked[offset] == "{") - (masked[offset] == "}")
        if depth == 0:
            return offset + 1
    raise ValueError("unclosed source block")


generated, bodies = [], {}
for name, signature in (
    ("handleSendMessage", "void ControllerFixture::send(const std::string& text)"),
    ("handleComposeAction", "void ControllerFixture::compose(ChatComposeScreen::ActionIntent intent)"),
):
    method = masked.index("void UiController::" + name + "(")
    method_start = masked.index("{", method)
    method_end = close_brace(method_start)
    begin = masked.index("if (team_conv_active_)", method_start, method_end)
    end = close_brace(masked.index("{", begin, method_end))
    body = source[begin:end]
    assert "team_workflow_.sendText" in body and "UiActionFailure::StorageError" in body
    generated.append(signature + "\n{\n" + body + "\n}\n")
    bodies[name] = {
        "first_line": source.count("\n", 0, begin) + 1,
        "last_line": source.count("\n", 0, end) + 1,
        "body_sha256": hashlib.sha256(body.encode()).hexdigest(),
    }
output.write_text("\n".join(generated), encoding="utf-8")
output.with_suffix(".json").write_text(json.dumps({
    "source": str(source_path), "source_sha256": hashlib.sha256(source_path.read_bytes()).hexdigest(),
    "generated_sha256": hashlib.sha256(output.read_bytes()).hexdigest(), "branches": bodies,
    "scope": "Exact Team branch bodies; remaining controller/LVGL lifecycle is not executed",
}, indent=2) + "\n", encoding="utf-8")
