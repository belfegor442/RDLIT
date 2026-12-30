import json, hashlib
from pathlib import Path
from collections import Counter
ROOT=Path(r"D:\NorthAssembly\RDLIT\training")
tr=ROOT/"dataset"/"train-v5.jsonl"
va=ROOT/"dataset"/"validation-v5.jsonl"
def load(p):
    rows=[json.loads(s) for s in p.read_text(encoding="utf-8").splitlines() if s.strip()]
    return rows
a,b=load(tr),load(va)
prompts={r["messages"][0]["content"] for r in a}
vp={r["messages"][0]["content"] for r in b}
inputs=[r["messages"][1]["content"] for r in a]
vinputs=[r["messages"][1]["content"] for r in b]
assert len(prompts)==1 and prompts==vp
assert len(inputs)==len(set(inputs))
assert not (set(inputs)&set(vinputs))
system=next(iter(prompts))
assert "Un ISO válido no es ambiguo" in system
assert "YYYY-MM-DD" in system and "Otros formatos numéricos" in system
assert "su madre, X" in system and "no añadas X a persons" in system
counts=Counter(r.get("category","base") for r in a)
bad=[]
for rows in (a,b):
  for row in rows:
    raw=row["messages"][1]["content"].split("ORIGINAL TEXT:\n",1)[1]
    expected=json.loads(row["messages"][2]["content"])
    for p in expected["persons"]:
      if p["evidence"] not in raw or p["name"] not in p["evidence"]: bad.append(("person",raw,p))
    for f in expected["facts"]:
      if f["evidence"] not in raw or f["subject_name"] not in f["evidence"]: bad.append(("fact",raw,f))
    for rev in expected["review"]:
      if rev["evidence"] and rev["evidence"] not in raw: bad.append(("review",raw,rev))
assert not bad, bad[:3]
print(json.dumps({"train":len(a),"validation":len(b),"prompt_chars":len(system),"prompt_sha256":hashlib.sha256(system.encode()).hexdigest(),"unique_train":len(set(inputs)),"train_val_overlap":0,"categories":counts,"evidence_errors":0},ensure_ascii=False,indent=2))