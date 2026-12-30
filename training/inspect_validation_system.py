import json
from pathlib import Path
p=Path("D:/NorthAssembly/RDLIT/training/dataset/validation.jsonl")
row=json.loads(p.read_text(encoding="utf-8").splitlines()[0])
s=row["messages"][0]["content"]
print("SYSTEM_LEN",len(s))
print("SYSTEM_HEAD",repr(s[:1200]))
print("SYSTEM_TAIL",repr(s[-1000:]))
print("MESSAGES",[(m.get("role"),len(m.get("content",""))) for m in row["messages"]])