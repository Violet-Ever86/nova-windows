"""x64 Native Tools: python nova/tests/tsf-list-selection.py <directory with rime.dll and data>"""

from pathlib import Path
import re
import subprocess
import sys
import tempfile


def main(runtime):
    tests = Path(__file__).resolve().parent
    repo = tests.parents[1]
    # Like test-mode-key-release.sh, compile the actual handler bodies. The
    # substitute host supplies a deterministic clock and no keyboard/window.
    source = (repo / "WeaselTSF/KeyEventSink.cpp").read_text(encoding="utf-8")
    bodies = []
    for name in ("IsShiftKey", "IsModeKeyRelease", "IsOtherModifier",
                 "OnTestKeyDown", "OnKeyDown", "OnTestKeyUp", "OnKeyUp"):
        pattern = r"^(?:static bool |STDMETHODIMP WeaselTSF::)" + name + r"\(.*?^\}"
        body = re.search(pattern, source, re.MULTILINE | re.DOTALL)
        if not body:
            raise ValueError(f"missing TSF handler {name}")
        bodies.append(body.group())
    if not (runtime / "rime.dll").is_file() or not (runtime / "data/build/nova.schema.yaml").is_file():
        raise ValueError("Expected a built Nova runtime with rime.dll and data/build/nova.schema.yaml")
    with tempfile.TemporaryDirectory(prefix="nova-list-") as directory:
        work = Path(directory)
        (work / "key-handlers.inc").write_text("\n".join(bodies), encoding="utf-8")
        subprocess.run(["cl", "/nologo", "/std:c++17", "/utf-8", "/EHsc", "/MT",
                        f"/I{repo / 'include'}", f"/I{work}", tests / "tsf_list_selection.cpp",
                        "/Fe:list.exe"], cwd=work, check=True)
        subprocess.run([work / "list.exe", runtime], cwd=work, check=True)


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
