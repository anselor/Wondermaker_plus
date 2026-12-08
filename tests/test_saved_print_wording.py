"""User-facing Klipper messages call power-loss recovery a "saved print".

Internal names, variables, docstrings and log-only lines keep their names.
"""
import ast
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
JARGON = re.compile(r"\bPLR\b|power[- ]?loss", re.IGNORECASE)
MESSAGE_CALLS = {"respond_info", "respond_raw", "error", "ValueError", "RuntimeError",
                 "refuse", "CommandError"}


def _call_name(node):
    func = node.func
    return func.attr if isinstance(func, ast.Attribute) else getattr(func, "id", "")


def _message_strings(path):
    tree = ast.parse(path.read_text(encoding="utf-8"))
    for node in ast.walk(tree):
        if isinstance(node, ast.Call) and _call_name(node) in MESSAGE_CALLS:
            for arg in node.args:
                for part in ast.walk(arg):
                    if isinstance(part, ast.Constant) and isinstance(part.value, str):
                        yield node.lineno, part.value


def test_klipper_messages_do_not_use_plr_jargon():
    found = []
    for path in sorted((ROOT / "klipper_extras").glob("*.py")):
        if path.name.startswith("test_"):
            continue
        found += ["%s:%d %s" % (path.name, line, text)
                  for line, text in _message_strings(path) if JARGON.search(text)]
    assert found == []


def test_macro_console_lines_do_not_use_plr_jargon():
    found = []
    for path in sorted((ROOT / "config/live").glob("*.cfg")):
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            if (re.search(r"\b(RESPOND|M118|action_respond_info|action_raise_error)\b", line)
                    and JARGON.search(line)):
                found.append("%s:%d %s" % (path.name, number, line.strip()))
    assert found == []


def test_recovery_storage_refusals_say_saved_print():
    import sys
    sys.path.insert(0, str(ROOT / "klipper_extras"))
    from wmp_plr_records import PowerLossCheckpointWriter
    import pytest
    with pytest.raises(ValueError, match="^The saved print clearance height is invalid$"):
        PowerLossCheckpointWriter._height(float("nan"))
