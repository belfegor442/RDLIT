import json,re
from pathlib import Path
ROOT=Path("D:/NorthAssembly/RDLIT/training")
TRAIN=ROOT/"dataset"/"train-v4.jsonl"
VALID=ROOT/"dataset"/"validation-v4.jsonl"
errors=[]
rows=[json.loads(x) for x in TRAIN.read_text(encoding="utf-8").splitlines() if x.strip()]
seen=set(); systems=set(); cats={}; counts={"rows":len(rows),"persons":0,"facts":0,"reviews":0,"origin_facts":0,"birth_facts":0,"birthplace_origin_facts":0,"duplicate_inputs":0,"invalid_person_evidence":0,"invalid_fact_evidence":0,"invalid_review_evidence":0,"unexplained_birthplace_origin":0}
origin_cues=("originario de ","originaria de ","procede de ","proviene de ","es de ","país de origen de ","pais de origen de ")
for i,row in enumerate(rows):
    msgs=row["messages"]; systems.add(msgs[0]["content"])
    original=msgs[1]["content"].split("ORIGINAL TEXT:"+chr(10),1)[1]
    expected=json.loads(msgs[2]["content"])
    if original in seen: counts["duplicate_inputs"]+=1; errors.append((i,"duplicate",original))
    seen.add(original)
    cat=row.get("category","base"); cats[cat]=cats.get(cat,0)+1
    for p in expected["persons"]:
        counts["persons"]+=1
        if not p.get("evidence") or p["evidence"] not in original or p["name"] not in p["evidence"]:
            counts["invalid_person_evidence"]+=1; errors.append((i,"person_evidence",original))
    for f in expected["facts"]:
        counts["facts"]+=1
        ev=f.get("evidence","")
        if not ev or ev not in original or f["subject_name"] not in ev:
            counts["invalid_fact_evidence"]+=1; errors.append((i,"fact_evidence",original))
        if f["field"]=="origin_country": counts["origin_facts"]+=1
        if f["field"]=="birth_date": counts["birth_facts"]+=1
        low=original.casefold()
        if f["field"]=="origin_country" and re.search(r"\bnaci[oó]\b|lugar de nacimiento|ciudad natal|vino al mundo",low):
            counts["birthplace_origin_facts"]+=1
            if not any(cue in ev.casefold() for cue in origin_cues):
                counts["unexplained_birthplace_origin"]+=1; errors.append((i,"birthplace_origin_without_explicit_origin_clause",original))
    for r in expected["review"]:
        counts["reviews"]+=1
        if r.get("evidence") and r["evidence"] not in original:
            counts["invalid_review_evidence"]+=1; errors.append((i,"review_evidence",original))
system_ok=(len(systems)==1 and "NUNCA demuestra origin_country" in next(iter(systems)) and "Una cláusula sobre madre" in next(iter(systems)))
valid=[json.loads(x) for x in VALID.read_text(encoding="utf-8").splitlines() if x.strip()]
valid_systems={r["messages"][0]["content"] for r in valid}
result={"counts":counts,"categories":cats,"unique_system_prompts":len(systems),"system_contains_guard":system_ok,
        "validation_rows":len(valid),"validation_system_matches_train":len(valid_systems)==1 and valid_systems==systems,
        "errors_total":len(errors),"errors_first":errors[:20]}
print("V4_DATA_AUDIT",json.dumps(result,ensure_ascii=False),flush=True)
if errors or len(systems)!=1 or not system_ok or len(valid)!=150 or valid_systems!=systems:
    raise SystemExit(2)