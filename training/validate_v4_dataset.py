import json, re
from pathlib import Path
ROOT = Path("D:/NorthAssembly/RDLIT/training")
for split in ("train", "validation"):
    p = ROOT / "dataset" / f"{split}-v4.jsonl"
    if not p.exists():
        print("MISSING", str(p))
        continue
    rows = [json.loads(x) for x in p.read_text(encoding="utf-8").splitlines() if x.strip()]
    seen = {}
    systems = set()
    counts = {
        "rows": len(rows), "birthplace_mentions": 0, "birthplace_origin_false_labels": 0,
        "origin_fact_labels": 0, "birth_date_fact_labels": 0,
        "bad_person_evidence": 0, "bad_fact_evidence": 0,
        "bad_review_evidence": 0, "duplicates": 0, "duplicate_conflicts": 0,
        "empty_person_facts": 0, "schema_errors": 0
    }
    bad_examples = []
    for i, row in enumerate(rows):
        msgs = row.get("messages", [])
        if len(msgs) != 3:
            counts["schema_errors"] += 1
            continue
        systems.add(msgs[0].get("content", ""))
        original = msgs[1].get("content", "").split("ORIGINAL TEXT:" + chr(10), 1)[-1]
        try:
            expected = json.loads(msgs[2].get("content", ""))
            if set(expected) != {"persons", "facts", "review"}:
                counts["schema_errors"] += 1
                continue
        except Exception:
            counts["schema_errors"] += 1
            continue
        if original in seen:
            counts["duplicates"] += 1
            if seen[original] != msgs[2]["content"]:
                counts["duplicate_conflicts"] += 1
                if len(bad_examples) < 10:
                    bad_examples.append({"kind":"duplicate_conflict","input":original})
        else:
            seen[original] = msgs[2]["content"]
        low = original.casefold()
        if "nació en " in low or "nacido en " in low or "nacida en " in low or "lugar de nacimiento" in low:
            counts["birthplace_mentions"] += 1
        persons = expected.get("persons", [])
        facts = expected.get("facts", [])
        if not persons and not facts:
            counts["empty_person_facts"] += 1
        for person in persons:
            ev = person.get("evidence", "")
            if not ev or ev not in original or person.get("name", "") not in ev:
                counts["bad_person_evidence"] += 1
        for fact in facts:
            field = fact.get("field")
            counts["origin_fact_labels" if field == "origin_country" else "birth_date_fact_labels"] += 1
            ev = fact.get("evidence", "")
            if not ev or ev not in original or fact.get("subject_name", "") not in ev:
                counts["bad_fact_evidence"] += 1
            if field == "origin_country" and ("nació en " in ev.casefold() or "nacido en " in ev.casefold() or "nacida en " in ev.casefold()):
                counts["birthplace_origin_false_labels"] += 1
                if len(bad_examples) < 10:
                    bad_examples.append({"kind":"birthplace_labeled_origin","input":original,"fact":fact})
        for item in expected.get("review", []):
            ev = item.get("evidence", "")
            if ev and ev not in original:
                counts["bad_review_evidence"] += 1
    print("SPLIT", split, json.dumps(counts, ensure_ascii=False))
    print("SYSTEM_PROMPT_VARIANTS", len(systems))
    if bad_examples:
        print("BAD_EXAMPLES", json.dumps(bad_examples, ensure_ascii=False))