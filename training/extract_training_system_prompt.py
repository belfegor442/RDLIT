import json
from pathlib import Path
root=Path("D:/NorthAssembly/RDLIT/training")
lines=(root/"dataset"/"train.jsonl").read_text(encoding="utf-8").splitlines()
systems=set()
for line in lines:
    row=json.loads(line)
    systems.add(row["messages"][0]["content"])
if len(systems)!=1:
    raise SystemExit("Training dataset has inconsistent system prompts: "+str(len(systems)))
system=next(iter(systems))
out=Path("D:/NorthAssembly/RDLIT/training/evaluation/training-system-prompt.txt")
out.write_text(system,encoding="utf-8")
print("SYSTEM_PROMPT_EXTRACTED",len(system),"chars",str(out),flush=True)