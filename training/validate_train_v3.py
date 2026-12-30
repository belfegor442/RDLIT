import json
from pathlib import Path
ROOT = Path("D:/NorthAssembly/RDLIT/training")
p = ROOT / "dataset" / "train-v3.jsonl"
counts = {"rows": 0, "facts": 0, "persons": 0, "invalid_person_evidence": 0,
          "invalid_fact_evidence": 0, "invalid_review_evidence": 0, "duplicate_inputs": 0}
seen = set()
for line_no, line in enumerate(p.read_text(encoding="utf-8").splitlines(), 1):
    if not line.strip():
        continue
    row = json.loads(line)
    msgs = row["messages"]
    original = msgs[1]["content"].split("ORIGINAL TEXT:" + chr(10), 1)[1]
    expected = json.loads(msgs[2]["content"])
    counts["rows"] += 1
    if original in seen:
        counts["duplicate_inputs"] += 1
    seen.add(original)
    for person in expected["persons"]:
        counts["persons"] += 1
        ev = person["evidence"]
        if not ev or ev not in original or person["name"] not in ev:
            counts["invalid_person_evidence"] += 1
    for fact in expected["facts"]:
        counts["facts"] += 1
        ev = fact["evidence"]
        if not ev or ev not in original or fact["subject_name"] not in ev:
            counts["invalid_fact_evidence"] += 1
    for review in expected["review"]:
        ev = review["evidence"]
        if ev and ev not in original:
            counts["invalid_review_evidence"] += 1
print("DATASET_VALIDATION", json.dumps(counts, ensure_ascii=True), flush=True)
if any(counts[k] for k in ("invalid_person_evidence", "invalid_fact_evidence", "invalid_review_evidence", "duplicate_inputs")):
    raise SystemExit(2)