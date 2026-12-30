import json, re, hashlib
from pathlib import Path
ROOT=Path("D:/NorthAssembly/RDLIT/training")
for fname in ("train.jsonl","train-v3.jsonl","validation.jsonl"):
    p=ROOT/"dataset"/fname
    rows=[json.loads(x) for x in p.read_text(encoding="utf-8").splitlines() if x.strip()]
    counts={"rows":len(rows),"unique_systems":0,"birth_cue":0,"birth_cue_false_origin":0,
            "birth_cue_with_review":0,"birth_cue_without_review":0,"origin_facts":0,
            "review_rows":0,"ambiguous_numeric_birth":0}
    systems=set()
    examples=[]
    for row in rows:
        msgs=row["messages"]
        system=msgs[0]["content"]
        systems.add(hashlib.sha256(system.encode("utf-8")).hexdigest())
        original=msgs[1]["content"].split("ORIGINAL TEXT:"+chr(10),1)[1]
        exp=json.loads(msgs[2]["content"])
        low=original.casefold()
        is_birth=bool(re.search(r"\bnaci[oó]\b|\bnacido\b|\bnacida\b|lugar de nacimiento|ciudad natal|vino al mundo",low))
        facts=exp.get("facts",[])
        has_origin=any(f.get("field")=="origin_country" for f in facts)
        has_review=bool(exp.get("review",[]))
        counts["origin_facts"]+=sum(f.get("field")=="origin_country" for f in facts)
        counts["review_rows"]+=int(has_review)
        if is_birth:
            counts["birth_cue"]+=1
            counts["birth_cue_false_origin"]+=int(has_origin)
            counts["birth_cue_with_review"]+=int(has_review)
            counts["birth_cue_without_review"]+=int(not has_review)
            if has_origin or not has_review:
                examples.append({"text":original,"facts":facts,"review":exp.get("review",[])})
        if is_birth and re.search(r"\b\d{1,2}[./-]\d{1,2}[./-]\d{4}\b",original):
            counts["ambiguous_numeric_birth"]+=1
    counts["unique_systems"]=len(systems)
    print("AUDIT",fname,json.dumps(counts,ensure_ascii=True))
    for e in examples[:40]:
        print("BIRTH_LABEL",json.dumps(e,ensure_ascii=True))