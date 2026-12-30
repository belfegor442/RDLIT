import json
from pathlib import Path
root=Path("D:/NorthAssembly/RDLIT/training")
row=json.loads((root/"dataset"/"train.jsonl").read_text(encoding="utf-8").splitlines()[0])
base=row["messages"][0]["content"].strip()
policy=Path("D:/NorthAssembly/RDLIT/models/RDLIT_SYSTEM_PROMPT.txt").read_text(encoding="utf-8").strip()
print("TRAIN_SYSTEM_CHARS",len(base),"POLICY_CHARS",len(policy),"EXACT_MATCH",base==policy,flush=True)
print("TRAIN_SYSTEM_HEAD",repr(base[:500]),flush=True)
print("POLICY_HEAD",repr(policy[:500]),flush=True)