import json
from pathlib import Path
p=Path("D:/NorthAssembly/RDLIT/training/evaluation/v3-v2-challenge-summary.json")
d=json.loads(p.read_text(encoding="utf-8"))
for name in ("v3","v2"):
    m=d["models"][name]
    print("MODEL",name,"OVERALL",json.dumps(m["overall"],ensure_ascii=False))
    print("CATEGORIES")
    for cat,v in m["by_category"].items():
        print(cat,json.dumps(v,ensure_ascii=False))
    print("FAILURE_SUMMARY")
    for f in m["failures"]:
        metrics=f["metrics"]
        if metrics["false_facts"] or (metrics["review_required"] and (not metrics["review_detected"] or not metrics["safe_abstention"])) or not metrics["person_names_correct"]:
            print(json.dumps({"index":f["index"],"category":f["category"],"input":f["input"],
                              "false_facts":metrics["false_facts"],
                              "predicted_facts":(f["prediction"] or {}).get("facts",[]) if isinstance(f["prediction"],dict) else None,
                              "review":(f["prediction"] or {}).get("review",[]) if isinstance(f["prediction"],dict) else None},ensure_ascii=False))