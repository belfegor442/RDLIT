import json
from pathlib import Path
ROOT = Path("D:/NorthAssembly/RDLIT/training")
for split in ("train", "validation"):
    path = ROOT / "dataset" / (split + ".jsonl")
    rows = [json.loads(x) for x in path.read_text(encoding="utf-8").splitlines() if x.strip()]
    birth_place = []
    explicit_origin = []
    for i, row in enumerate(rows):
        msgs = row["messages"]
        original = msgs[1]["content"].split("ORIGINAL TEXT:" + chr(10), 1)[1]
        expected = json.loads(msgs[2]["content"])
        low = original.casefold()
        if "nació en" in low or "nacido en" in low or "nacida en" in low or "lugar de nacimiento" in low:
            birth_place.append((i, original, expected))
        if "originario" in low or "país de origen" in low or "es de " in low:
            explicit_origin.append((i, original, expected))
    print("SPLIT", split, "ROWS", len(rows), "BIRTHPLACE", len(birth_place), "EXPLICIT_ORIGIN", len(explicit_origin))
    for item in birth_place[:30]:
        print("BIRTHPLACE_CASE", item[0], ascii(item[1]), "EXPECTED", json.dumps(item[2], ensure_ascii=True))
print("UTF8_CHECK")
for row in [json.loads(x) for x in (ROOT / "dataset" / "validation.jsonl").read_text(encoding="utf-8").splitlines()]:
    original = row["messages"][1]["content"].split("ORIGINAL TEXT:" + chr(10), 1)[1]
    if "Celia" in original:
        print("CELIA_ASCII", ascii(original), "CODEPOINTS", [ord(c) for c in original if ord(c) > 127])