import json
from pathlib import Path
p = Path("D:/NorthAssembly/RDLIT/training/evaluation/v3_challenge.jsonl")
rows = [json.loads(x) for x in p.read_text(encoding="utf-8").splitlines() if x.strip()]
errors = []
for i, row in enumerate(rows):
    msgs = row["messages"]
    original = msgs[1]["content"].split("ORIGINAL TEXT:" + chr(10), 1)[1]
    expected = json.loads(msgs[2]["content"])
    for person in expected["persons"]:
        if person["evidence"] not in original or person["name"] not in person["evidence"]:
            errors.append((i, "person_evidence", person))
    for fact in expected["facts"]:
        if fact["evidence"] not in original or fact["subject_name"] not in fact["evidence"]:
            errors.append((i, "fact_evidence", fact))
    for item in expected["review"]:
        if item["evidence"] and item["evidence"] not in original:
            errors.append((i, "review_evidence", item))
print("CHALLENGE_SOURCE_VALIDATION", json.dumps({
    "cases": len(rows),
    "categories": {c: sum(1 for r in rows if r["category"] == c) for c in sorted(set(r["category"] for r in rows))},
    "invalid_evidence_items": len(errors),
    "errors": errors[:10]
}, ensure_ascii=False), flush=True)
if errors or len(rows) != 55:
    raise SystemExit(2)