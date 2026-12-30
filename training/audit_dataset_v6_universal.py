import json, hashlib
from pathlib import Path
from collections import Counter
ROOT=Path(r"D:\NorthAssembly\RDLIT\training")
DATA=ROOT/"dataset"
SYSTEM=None
def load(name):
 p=DATA/name
 rows=[json.loads(s) for s in p.read_text(encoding="utf-8").splitlines() if s.strip()]
 return rows
tr=load("train-v6-universal.jsonl")
va=load("validation-v6-universal.jsonl")
assert tr and va
prompts={x["messages"][0]["content"] for x in tr}
assert len(prompts)==1 and prompts=={x["messages"][0]["content"] for x in va}
SYSTEM=next(iter(prompts))
assert "No uses una lista cerrada de atributos" in SYSTEM
assert "crea un identificador field" in SYSTEM
def raw(x):
 s=x["messages"][1]["content"]
 assert s.startswith("ORIGINAL TEXT:\n")
 return s.split("ORIGINAL TEXT:\n",1)[1]
inputs_tr=[raw(x) for x in tr]; inputs_va=[raw(x) for x in va]
assert len(inputs_tr)==len(set(inputs_tr)), "duplicate train input"
assert len(inputs_va)==len(set(inputs_va)), "duplicate validation input"
assert not(set(inputs_tr)&set(inputs_va)), "train/validation leakage"
fields=Counter(); errors=[]
for split,rows in [("train",tr),("validation",va)]:
 for i,x in enumerate(rows,1):
  assert [m["role"] for m in x["messages"]]==["system","user","assistant"]
  r=raw(x); out=json.loads(x["messages"][2]["content"])
  assert set(out)=={"persons","facts","review"}
  for p in out["persons"]:
   if p["name"] not in p["evidence"] or p["evidence"] not in r: errors.append((split,i,"person",p))
  for f in out["facts"]:
   fields[f["field"]]+=1
   if not f["field"] or not f["value"] or f["evidence"] not in r or f["subject_name"] not in f["evidence"]:
    errors.append((split,i,"fact",f))
  for v in out["review"]:
   if v["evidence"] and v["evidence"] not in r: errors.append((split,i,"review",v))
assert not errors, errors[:5]
report={"train":len(tr),"validation":len(va),"fields":dict(fields),
 "unique_train":len(set(inputs_tr)),"train_validation_overlap":0,
 "evidence_errors":0,"system_prompt_sha256":hashlib.sha256(SYSTEM.encode()).hexdigest()}
(ROOT/"reports"/"v6-universal-dataset-audit.json").write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding="utf-8")
print(json.dumps(report,ensure_ascii=False,indent=2))