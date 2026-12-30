import json
from pathlib import Path
p = Path("D:/NorthAssembly/RDLIT/training/dataset/train-v4.jsonl")
row = json.loads(p.read_text(encoding="utf-8").splitlines()[0])
print("SYSTEM_PROMPT_BEGIN")
print(row["messages"][0]["content"])
print("SYSTEM_PROMPT_END")
print("USER_SAMPLE", repr(row["messages"][1]["content"]))
print("ASSISTANT_SAMPLE", row["messages"][2]["content"])