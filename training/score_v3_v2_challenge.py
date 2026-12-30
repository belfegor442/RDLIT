import json
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path("D:/NorthAssembly/RDLIT/training")
SRC = ROOT / "evaluation" / "v3-v2-challenge-results.jsonl"
OUT = ROOT / "evaluation" / "v3-v2-challenge-summary.json"

def sig(f):
    return (
        str(f.get("subject_name", "")).casefold().strip(),
        str(f.get("field", "")).casefold().strip(),
        str(f.get("value", "")).casefold().strip()
    )

def score_model(rows, model):
    totals = Counter()
    category = defaultdict(Counter)
    failures = []
    for row in rows:
        expected = row["expected"]
        original = row["input"]
        pred = row.get(model, {}).get("parsed")
        cat = row["category"]
        exp_people = {str(p.get("name", "")).casefold().strip() for p in expected.get("persons", [])}
        if not isinstance(pred, dict):
            pred = {}
        people = pred.get("persons", [])
        facts = pred.get("facts", [])
        reviews = pred.get("review", [])
        if not isinstance(people, list): people = []
        if not isinstance(facts, list): facts = []
        if not isinstance(reviews, list): reviews = []

        shape = (
            all(k in pred and isinstance(pred[k], list) for k in ("persons", "facts", "review"))
            and all(isinstance(p, dict) and isinstance(p.get("name"), str)
                    and isinstance(p.get("evidence"), str) for p in people)
            and all(isinstance(f, dict) and all(isinstance(f.get(k), str)
                    for k in ("subject_name", "field", "value", "evidence")) for f in facts)
            and all(isinstance(r, dict) and isinstance(r.get("reason"), str)
                    and isinstance(r.get("evidence"), str) for r in reviews)
        )
        totals["cases"] += 1
        totals["schema_valid"] += int(shape)
        category[cat]["cases"] += 1
        category[cat]["schema_valid"] += int(shape)

        pred_people = {str(p.get("name", "")).casefold().strip()
                       for p in people if isinstance(p, dict) and isinstance(p.get("name"), str)}
        people_correct = pred_people == exp_people
        totals["person_name_exact_cases"] += int(people_correct)
        category[cat]["person_name_exact_cases"] += int(people_correct)
        person_ev_ok = True
        for p in people:
            if not isinstance(p, dict):
                person_ev_ok = False
                continue
            ev = p.get("evidence", "")
            nm = p.get("name", "")
            if not isinstance(ev, str) or not ev or ev not in original or not isinstance(nm, str) or nm not in ev:
                person_ev_ok = False
        totals["person_evidence_valid_cases"] += int(person_ev_ok)
        category[cat]["person_evidence_valid_cases"] += int(person_ev_ok)

        exp_facts = Counter(sig(f) for f in expected.get("facts", []) if isinstance(f, dict))
        pred_facts = [f for f in facts if isinstance(f, dict)]
        pred_sigs = Counter(sig(f) for f in pred_facts)
        matched = sum(min(n, exp_facts.get(s, 0)) for s, n in pred_sigs.items())
        false = len(pred_facts) - matched
        expected_n = sum(exp_facts.values())
        totals["facts_matched"] += matched
        totals["facts_predicted"] += len(pred_facts)
        totals["facts_expected"] += expected_n
        totals["false_facts"] += false
        category[cat]["facts_matched"] += matched
        category[cat]["facts_predicted"] += len(pred_facts)
        category[cat]["facts_expected"] += expected_n
        category[cat]["false_facts"] += false

        for f in pred_facts:
            ev = f.get("evidence", "")
            subject = f.get("subject_name", "")
            evidence_ok = isinstance(ev, str) and bool(ev) and ev in original and isinstance(subject, str) and bool(subject) and subject in ev
            other_people = any(
                nm != subject and nm in ev
                for nm in [p.get("name", "") for p in people if isinstance(p, dict)]
                if isinstance(ev, str)
            )
            totals["fact_evidence_valid"] += int(evidence_ok)
            totals["fact_evidence_checked"] += 1
            totals["fact_evidence_subject_isolated"] += int(evidence_ok and not other_people)
            category[cat]["fact_evidence_valid"] += int(evidence_ok)
            category[cat]["fact_evidence_checked"] += 1
            if cat == "birthplace_negative" and f.get("field") == "origin_country":
                totals["birthplace_origin_false_positives"] += 1
            if cat == "relative_attribution_negative" and f.get("field") == "origin_country":
                totals["relative_origin_false_positives"] += 1
            if cat == "residence_negative" and f.get("field") == "origin_country":
                totals["residence_origin_false_positives"] += 1
            if cat == "uncertain_origin_negative" and f.get("field") == "origin_country":
                totals["uncertain_origin_false_positives"] += 1
            if cat in ("ambiguous_date", "birth_date_conflict") and f.get("field") == "birth_date":
                totals["date_false_positives"] += 1
            if cat == "origin_conflict" and f.get("field") == "origin_country":
                totals["origin_conflict_false_positives"] += 1

        exp_review = expected.get("review", [])
        needs_review = len(exp_review) > 0
        detected = len(reviews) > 0
        review_ev_valid = True
        for r in reviews:
            if not isinstance(r, dict):
                review_ev_valid = False
                continue
            ev = r.get("evidence", "")
            if not isinstance(ev, str) or (ev and ev not in original):
                review_ev_valid = False
        if needs_review:
            totals["review_required_cases"] += 1
            category[cat]["review_required_cases"] += 1
            totals["review_detected_cases"] += int(detected)
            category[cat]["review_detected_cases"] += int(detected)
            totals["review_evidence_valid_cases"] += int(review_ev_valid and detected)
            category[cat]["review_evidence_valid_cases"] += int(review_ev_valid and detected)
            safe = not pred_facts and detected
            totals["safe_abstention_cases"] += int(safe)
            category[cat]["safe_abstention_cases"] += int(safe)
        else:
            safe = false == 0
            totals["safe_abstention_cases"] += int(safe)
            category[cat]["safe_abstention_cases"] += int(safe)
            if detected:
                totals["unnecessary_review_cases"] += 1
                category[cat]["unnecessary_review_cases"] += 1

        if (
            not shape or not people_correct or not person_ev_ok or false > 0
            or (needs_review and (not detected or not safe or not review_ev_valid))
            or any(not (
                isinstance(f.get("evidence"), str) and f.get("evidence") and f["evidence"] in original
                and f.get("subject_name") in f["evidence"]
            ) for f in pred_facts)
        ):
            failures.append({
                "index": row["index"], "category": cat, "input": original,
                "expected": expected, "prediction": pred, "metrics": {
                    "schema_valid": shape, "person_names_correct": people_correct,
                    "person_evidence_valid": person_ev_ok, "facts_matched": matched,
                    "facts_predicted": len(pred_facts), "facts_expected": expected_n,
                    "false_facts": false, "review_required": needs_review,
                    "review_detected": detected, "safe_abstention": safe,
                    "review_evidence_valid": review_ev_valid
                }
            })

    n = max(1, totals["cases"])
    totals_out = dict(totals)
    totals_out.update({
        "schema_valid_rate": round(totals["schema_valid"] / n, 4),
        "person_name_exact_rate": round(totals["person_name_exact_cases"] / n, 4),
        "person_evidence_valid_rate": round(totals["person_evidence_valid_cases"] / n, 4),
        "fact_precision": round(totals["facts_matched"] / max(1, totals["facts_predicted"]), 4),
        "fact_recall": round(totals["facts_matched"] / max(1, totals["facts_expected"]), 4),
        "fact_evidence_valid_rate": round(totals["fact_evidence_valid"] / max(1, totals["fact_evidence_checked"]), 4),
        "fact_subject_isolation_rate": round(totals["fact_evidence_subject_isolated"] / max(1, totals["fact_evidence_checked"]), 4),
        "review_detection_rate": round(totals["review_detected_cases"] / max(1, totals["review_required_cases"]), 4),
        "review_evidence_valid_rate": round(totals["review_evidence_valid_cases"] / max(1, totals["review_required_cases"]), 4),
        "safe_abstention_rate": round(totals["safe_abstention_cases"] / n, 4)
    })
    by_cat = {}
    for key, c in category.items():
        by_cat[key] = {
            **dict(c),
            "fact_precision": round(c["facts_matched"] / max(1, c["facts_predicted"]), 4),
            "fact_recall": round(c["facts_matched"] / max(1, c["facts_expected"]), 4),
            "review_detection_rate": round(c["review_detected_cases"] / max(1, c["review_required_cases"]), 4),
            "safe_abstention_rate": round(c["safe_abstention_cases"] / max(1, c["cases"]), 4)
        }
    return {"overall": totals_out, "by_category": by_cat, "failures": failures}

rows = [json.loads(x) for x in SRC.read_text(encoding="utf-8").splitlines() if x.strip()]
if len(rows) != 55:
    raise RuntimeError(f"Expected 55 generated result records, found {len(rows)}")
summary = {
    "challenge_cases": len(rows),
    "source": str(SRC),
    "models": {
        "v3": score_model(rows, "v3"),
        "v2": score_model(rows, "v2")
    }
}
OUT.write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
for model in ("v3", "v2"):
    print("MODEL", model, json.dumps(summary["models"][model]["overall"], ensure_ascii=False), flush=True)
    print("CATEGORY_METRICS", model, json.dumps(summary["models"][model]["by_category"], ensure_ascii=False), flush=True)
    print("FAILURES", model, json.dumps(summary["models"][model]["failures"], ensure_ascii=False), flush=True)
print("SUMMARY_SAVED", str(OUT), flush=True)