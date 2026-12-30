import json
from pathlib import Path
p = Path("D:/NorthAssembly/RDLIT/training/dataset/train-v3.jsonl")
rows = [json.loads(x) for x in p.read_text(encoding="utf-8").splitlines() if x.strip()]
seen = {}
duplicates = []
conflicts = []
for i, row in enumerate(rows):
    msgs = row["messages"]
    original = msgs[1]["content"].split("ORIGINAL TEXT:" + chr(10), 1)[1]
    expected = msgs[2]["content"]
    if original in seen:
        prior_i, prior_expected = seen[original]
        if prior_expected == expected:
            duplicates.append((i, prior_i, original))
        else:
            conflicts.append((i, prior_i, original, prior_expected, expected))
    else:
        seen[original] = (i, expected)
print("DUPLICATE_SCAN", json.dumps({
    "rows": len(rows), "unique_inputs": len(seen),
    "redundant_duplicates": len(duplicates), "conflicting_duplicates": len(conflicts),
    "duplicate_examples": [{"current": i, "prior": j, "input": s} for i,j,s in duplicates[:12]],
    "conflict_examples": [{"current": i, "prior": j, "input": s} for i,j,s,_,_ in conflicts[:12]]
}, ensure_ascii=True), flush=True)
if conflicts:
    raise SystemExit(3)
clean = []
seen_inputs = set()
for row in rows:
    original = row["messages"][1]["content"].split("ORIGINAL TEXT:" + chr(10), 1)[1]
    if original in seen_inputs:
        continue
    seen_inputs.add(original)
    clean.append(row)
p.write_text("".join(json.dumps(r, ensure_ascii=False) + "\n" for r in clean), encoding="utf-8", newline="\n")
print("DEDUPLICATED_TRAIN_SET", len(clean), "removed", len(rows)-len(clean), flush=True)