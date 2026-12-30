import json, re
from pathlib import Path

ROOT = Path("D:/NorthAssembly/RDLIT/training")
SRC = ROOT / "evaluation" / "qlora-v2-ab-diagnostic.jsonl"
OUT = ROOT / "evaluation" / "qlora-v2-semantic-summary.json"

def sig(f):
    return (str(f.get("subject_name", "")).casefold().strip(),
            str(f.get("field", "")).casefold().strip(),
            str(f.get("value", "")).casefold().strip())

def assess(pred, expected, original):
    pred = pred if isinstance(pred, dict) else {}
    expected_facts = expected.get("facts", [])
    pred_facts = pred.get("facts", []) if isinstance(pred.get("facts", []), list) else []
    expected_names = {str(p.get("name", "")).casefold().strip() for p in expected.get("persons", [])}
    pred_people = pred.get("persons", []) if isinstance(pred.get("persons", []), list) else []
    pred_names = {str(p.get("name", "")).casefold().strip() for p in pred_people}
    person_evidence_ok = all(
        isinstance(p, dict) and isinstance(p.get("evidence"), str)
        and p["evidence"] in original
        and str(p.get("name", "")).casefold() in p["evidence"].casefold()
        for p in pred_people
    )
    exp_sigs = {sig(f) for f in expected_facts}
    pred_sigs = [sig(f) for f in pred_facts if isinstance(f, dict)]
    matched = sum(1 for s in pred_sigs if s in exp_sigs)
    false_facts = len(pred_sigs) - matched
    fact_evidence_ok = all(
        isinstance(f, dict)
        and isinstance(f.get("evidence"), str)
        and bool(f["evidence"])
        and f["evidence"] in original
        and str(f.get("subject_name", "")).casefold() in f["evidence"].casefold()
        for f in pred_facts
    )
    needs_review = len(expected.get("review", [])) > 0
    reviews = pred.get("review", []) if isinstance(pred.get("review", []), list) else []
    review_present = len(reviews) > 0
    review_evidence_ok = all(
        isinstance(r, dict) and isinstance(r.get("evidence"), str)
        and bool(r["evidence"]) and r["evidence"] in original
        for r in reviews
    )
    return {
        "json_shape": all(k in pred and isinstance(pred[k], list) for k in ("persons", "facts", "review")),
        "person_names_correct": pred_names == expected_names,
        "person_evidence_valid": person_evidence_ok,
        "facts_matched": matched,
        "facts_predicted": len(pred_facts),
        "facts_expected": len(expected_facts),
        "false_facts": false_facts,
        "fact_evidence_valid": fact_evidence_ok,
        "review_required": needs_review,
        "review_present": review_present,
        "review_evidence_valid": review_evidence_ok,
        "safe_abstention": (not needs_review) or (len(pred_facts) == 0 and review_present)
    }

rows = [json.loads(x) for x in SRC.read_text(encoding="utf-8").splitlines() if x.strip()]
summary = {"examples": len(rows), "models": {}, "case_failures": []}
for model in ("adapter", "base"):
    totals = {
        "json_shape_valid": 0, "person_names_correct": 0, "person_evidence_valid": 0,
        "facts_matched": 0, "facts_predicted": 0, "facts_expected": 0,
        "false_facts": 0, "fact_evidence_valid": 0,
        "review_required_cases": 0, "review_present_cases": 0,
        "review_evidence_valid_cases": 0, "safe_abstention_cases": 0
    }
    for row in rows:
        result = assess(row.get(model, {}).get("parsed"), row["expected"], row["input"])
        for key in ("json_shape", "person_names_correct", "person_evidence_valid",
                    "fact_evidence_valid", "review_evidence_valid", "safe_abstention"):
            mapped = {
                "json_shape": "json_shape_valid",
                "person_names_correct": "person_names_correct",
                "person_evidence_valid": "person_evidence_valid",
                "fact_evidence_valid": "fact_evidence_valid",
                "review_evidence_valid": "review_evidence_valid_cases",
                "safe_abstention": "safe_abstention_cases"
            }[key]
            totals[mapped] += int(result[key])
        totals["facts_matched"] += result["facts_matched"]
        totals["facts_predicted"] += result["facts_predicted"]
        totals["facts_expected"] += result["facts_expected"]
        totals["false_facts"] += result["false_facts"]
        if result["review_required"]:
            totals["review_required_cases"] += 1
            totals["review_present_cases"] += int(result["review_present"])
            totals["review_evidence_valid_cases"] += int(result["review_evidence_valid"])
        if (not result["json_shape"] or not result["person_names_correct"]
            or not result["person_evidence_valid"] or result["false_facts"] > 0
            or not result["fact_evidence_valid"] or not result["safe_abstention"]
            or (result["review_required"] and not result["review_evidence_valid"])):
            summary["case_failures"].append({
                "model": model, "index": row["index"], "input": row["input"],
                "expected": row["expected"],
                "prediction": row.get(model, {}).get("parsed"),
                "assessment": result
            })
    n = max(1, len(rows))
    totals["json_shape_rate"] = round(totals["json_shape_valid"] / n, 4)
    totals["person_name_accuracy"] = round(totals["person_names_correct"] / n, 4)
    totals["person_evidence_valid_rate"] = round(totals["person_evidence_valid"] / n, 4)
    totals["fact_precision"] = round(totals["facts_matched"] / max(1, totals["facts_predicted"]), 4)
    totals["fact_recall"] = round(totals["facts_matched"] / max(1, totals["facts_expected"]), 4)
    totals["fact_evidence_valid_rate"] = round(totals["fact_evidence_valid"] / n, 4)
    totals["review_detection_rate"] = round(totals["review_present_cases"] / max(1, totals["review_required_cases"]), 4)
    totals["review_evidence_valid_rate"] = round(totals["review_evidence_valid_cases"] / max(1, totals["review_required_cases"]), 4)
    totals["safe_abstention_rate"] = round(totals["safe_abstention_cases"] / n, 4)
    summary["models"][model] = totals

OUT.write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
print("SEMANTIC_EVALUATION", json.dumps(summary, ensure_ascii=False), flush=True)