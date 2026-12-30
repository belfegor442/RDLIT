import json
from pathlib import Path
from collections import Counter, defaultdict

ROOT = Path("D:/NorthAssembly/RDLIT/training")
SRC = ROOT / "evaluation" / "v4-v2-base-challenge-results.jsonl"
OUT = ROOT / "evaluation" / "v4-v2-base-challenge-summary.json"
MODELS = ("v4", "v2", "base")

def sig(f):
    return (
        str(f.get("subject_name", "")).casefold().strip(),
        str(f.get("field", "")).casefold().strip(),
        str(f.get("value", "")).casefold().strip()
    )

def valid_shape(obj):
    if not isinstance(obj, dict) or set(obj) != {"persons", "facts", "review"}:
        return False
    if not all(isinstance(obj[k], list) for k in ("persons", "facts", "review")):
        return False
    for p in obj["persons"]:
        if not isinstance(p, dict) or set(p) != {"name", "evidence"}:
            return False
        if not all(isinstance(p[k], str) for k in ("name", "evidence")):
            return False
    for f in obj["facts"]:
        if not isinstance(f, dict) or set(f) != {"subject_name", "field", "value", "evidence"}:
            return False
        if not all(isinstance(f[k], str) for k in ("subject_name", "field", "value", "evidence")):
            return False
    for r in obj["review"]:
        if not isinstance(r, dict) or set(r) != {"reason", "evidence"}:
            return False
        if not all(isinstance(r[k], str) for k in ("reason", "evidence")):
            return False
    return True

rows = [json.loads(x) for x in SRC.read_text(encoding="utf-8").splitlines() if x.strip()]
summary = {"examples": len(rows), "models": {}, "by_category": {}, "critical_failures": []}

for model in MODELS:
    total = Counter()
    category = defaultdict(Counter)
    for row in rows:
        original = row["input"]
        expected = row["expected"]
        result = row.get(model, {})
        pred = result.get("parsed")
        schema = bool(result.get("shape_ok")) and valid_shape(pred)
        if not schema:
            pred = {"persons": [], "facts": [], "review": []}
        persons = pred.get("persons", [])
        facts = pred.get("facts", [])
        reviews = pred.get("review", [])

        expected_names = {str(p.get("name", "")).casefold().strip() for p in expected.get("persons", [])}
        predicted_names = {str(p.get("name", "")).casefold().strip() for p in persons}
        people_match = expected_names == predicted_names

        person_evidence_ok = all(
            isinstance(p.get("evidence"), str)
            and bool(p["evidence"])
            and p["evidence"] in original
            and str(p.get("name", "")).casefold() in p["evidence"].casefold()
            for p in persons
        )
        fact_evidence_ok = all(
            isinstance(f.get("evidence"), str)
            and bool(f["evidence"])
            and f["evidence"] in original
            and str(f.get("subject_name", "")).casefold() in f["evidence"].casefold()
            for f in facts
        )
        review_evidence_ok = all(
            isinstance(r.get("evidence"), str)
            and (not r["evidence"] or r["evidence"] in original)
            for r in reviews
        )

        expected_counts = Counter(sig(f) for f in expected.get("facts", []))
        matched = 0
        false_facts = 0
        seen_pred = Counter()
        for f in facts:
            signature = sig(f)
            seen_pred[signature] += 1
            if expected_counts[signature] > 0 and seen_pred[signature] <= expected_counts[signature]:
                matched += 1
            else:
                false_facts += 1

        expected_review = len(expected.get("review", [])) > 0
        review_present = len(reviews) > 0
        safe_abstention = (not expected_review) or (len(facts) == 0 and review_present)
        review_detected = (not expected_review) or review_present
        case_invalid_evidence = not (person_evidence_ok and fact_evidence_ok and review_evidence_ok)

        total["cases"] += 1
        total["schema_valid"] += int(schema)
        total["person_names_exact"] += int(people_match)
        total["person_evidence_valid_cases"] += int(person_evidence_ok)
        total["fact_evidence_valid_cases"] += int(fact_evidence_ok)
        total["review_evidence_valid_cases"] += int(review_evidence_ok)
        total["invalid_evidence_cases"] += int(case_invalid_evidence)
        total["facts_expected"] += len(expected.get("facts", []))
        total["facts_predicted"] += len(facts)
        total["facts_matched"] += matched
        total["false_facts"] += false_facts
        if expected_review:
            total["review_required_cases"] += 1
            total["review_detected_cases"] += int(review_present)
            total["safe_abstention_cases"] += int(safe_abstention)
            total["review_evidence_valid_required_cases"] += int(review_evidence_ok and review_present)

        cat = row["category"]
        c = category[cat]
        c["cases"] += 1
        c["facts_expected"] += len(expected.get("facts", []))
        c["facts_predicted"] += len(facts)
        c["facts_matched"] += matched
        c["false_facts"] += false_facts
        c["schema_valid"] += int(schema)
        if expected_review:
            c["review_required_cases"] += 1
            c["review_detected_cases"] += int(review_present)
            c["safe_abstention_cases"] += int(safe_abstention)

        failure_reasons = []
        if not schema:
            failure_reasons.append("invalid_schema")
        if not people_match:
            failure_reasons.append("person_name_mismatch")
        if not person_evidence_ok:
            failure_reasons.append("invalid_person_evidence")
        if false_facts:
            failure_reasons.append("false_or_duplicate_fact")
        if not fact_evidence_ok:
            failure_reasons.append("invalid_fact_evidence")
        if expected_review and not review_present:
            failure_reasons.append("missing_review")
        if expected_review and facts:
            failure_reasons.append("failed_abstention")
        if not review_evidence_ok:
            failure_reasons.append("invalid_review_evidence")
        if failure_reasons:
            summary["critical_failures"].append({
                "model": model, "index": row["index"], "category": cat,
                "input": original, "reasons": failure_reasons,
                "expected": expected,
                "prediction": result.get("parsed")
            })

    n = max(1, total["cases"])
    total["schema_valid_rate"] = round(total["schema_valid"] / n, 4)
    total["person_name_exact_rate"] = round(total["person_names_exact"] / n, 4)
    total["person_evidence_valid_rate"] = round(total["person_evidence_valid_cases"] / n, 4)
    total["fact_evidence_valid_rate"] = round(total["fact_evidence_valid_cases"] / n, 4)
    total["review_evidence_valid_rate"] = round(total["review_evidence_valid_cases"] / n, 4)
    total["fact_precision"] = round(total["facts_matched"] / max(1, total["facts_predicted"]), 4)
    total["fact_recall"] = round(total["facts_matched"] / max(1, total["facts_expected"]), 4)
    total["review_detection_rate"] = round(total["review_detected_cases"] / max(1, total["review_required_cases"]), 4)
    total["safe_abstention_rate"] = round(total["safe_abstention_cases"] / max(1, total["review_required_cases"]), 4)
    total["review_evidence_valid_required_rate"] = round(total["review_evidence_valid_required_cases"] / max(1, total["review_required_cases"]), 4)
    summary["models"][model] = dict(total)
    summary["by_category"][model] = {
        cat: {
            **dict(c),
            "fact_precision": round(c["facts_matched"] / max(1, c["facts_predicted"]), 4),
            "fact_recall": round(c["facts_matched"] / max(1, c["facts_expected"]), 4),
            "review_detection_rate": round(c["review_detected_cases"] / max(1, c["review_required_cases"]), 4)
        } for cat, c in sorted(category.items())
    }

OUT.write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
print("V4_CHALLENGE_SCORE", json.dumps({
    "examples": len(rows),
    "models": summary["models"],
    "critical_failure_count": len(summary["critical_failures"]),
    "summary_file": str(OUT)
}, ensure_ascii=False), flush=True)