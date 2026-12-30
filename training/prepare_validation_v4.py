import json
from pathlib import Path
ROOT=Path("D:/NorthAssembly/RDLIT/training")
train=ROOT/"dataset"/"train-v4.jsonl"
validation=ROOT/"dataset"/"validation.jsonl"
out=ROOT/"dataset"/"validation-v4.jsonl"
first=json.loads(train.read_text(encoding="utf-8").splitlines()[0])
system=first["messages"][0]["content"]
rows=[json.loads(x) for x in validation.read_text(encoding="utf-8").splitlines() if x.strip()]
for row in rows:
    row["messages"][0]["content"]=system
out.write_text("".join(json.dumps(r,ensure_ascii=False)+"\n" for r in rows),encoding="utf-8",newline="\n")
systems={r["messages"][0]["content"] for r in rows}
assert len(systems)==1 and next(iter(systems))==system
print("V4_VALIDATION_READY",json.dumps({"rows":len(rows),"system_prompt_chars":len(system),"unique_systems":len(systems),"output":str(out)}),flush=True)