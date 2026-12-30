import json
from pathlib import Path
from tokenizers import Tokenizer
root=Path(r"D:\NorthAssembly\RDLIT\training")
tok=Tokenizer.from_file(str(root/"adapters"/"rdlit-qwen3-4b-qlora-v4"/"tokenizer.json"))
for filename in ("train-v5.jsonl","validation-v5.jsonl"):
    rows=[json.loads(x) for x in (root/"dataset"/filename).read_text(encoding="utf-8").splitlines() if x.strip()]
    system=rows[0]["messages"][0]["content"]
    system_tokens=len(tok.encode(system).ids)
    chosen=sorted(rows,key=lambda r:len(r["messages"][1]["content"])+len(r["messages"][2]["content"]),reverse=True)[:12]
    results=[]
    for r in chosen:
        user=r["messages"][1]["content"]
        completion=r["messages"][2]["content"]+"<|im_end|>"
        prompt_len=len(tok.encode(system+"\n"+user).ids)+8
        completion_len=len(tok.encode(completion).ids)
        results.append({"category":r.get("category","base"),"prompt":prompt_len,
                        "completion":completion_len,"total":prompt_len+completion_len})
    print(filename,{"rows":len(rows),"system_tokens":system_tokens,
                    "max_total_top12":max(x["total"] for x in results),
                    "over_768":sum(x["total"]>768 for x in results),
                    "examples":results[:5]},flush=True)