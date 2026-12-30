import json, time, torch
from pathlib import Path
from datasets import Dataset
from unsloth import FastLanguageModel
from trl import SFTConfig, SFTTrainer

ROOT=Path("D:/NorthAssembly/RDLIT/training")
BASE_MODEL="Qwen/Qwen3-4B-Instruct-2507"
TRAIN_FILE=ROOT/"dataset"/"train-v4.jsonl"
VALID_FILE=ROOT/"dataset"/"validation-v4.jsonl"
OUT=ROOT/"outputs"/"rdlit-qwen3-4b-qlora-v4"
ADAPTER=ROOT/"adapters"/"rdlit-qwen3-4b-qlora-v4"
SEQ=768
OUT.mkdir(parents=True,exist_ok=True)
ADAPTER.mkdir(parents=True,exist_ok=True)

if not torch.cuda.is_available():
    raise RuntimeError("CUDA unavailable; refusing CPU training")
gpu=torch.cuda.get_device_name(0)
print("GPU",gpu,"VRAM_GB",round(torch.cuda.get_device_properties(0).total_memory/1024**3,2),flush=True)

model,tok=FastLanguageModel.from_pretrained(
    model_name=BASE_MODEL,max_seq_length=SEQ,dtype=torch.bfloat16,load_in_4bit=True
)
model=FastLanguageModel.get_peft_model(
    model,r=8,
    target_modules=["q_proj","k_proj","v_proj","o_proj","gate_proj","up_proj","down_proj"],
    lora_alpha=16,lora_dropout=0,bias="none",
    use_gradient_checkpointing="unsloth",random_state=20261214,
    max_seq_length=SEQ
)

def load_records(path):
    rows=[]
    for line_no,line in enumerate(path.read_text(encoding="utf-8").splitlines(),1):
        if not line.strip():
            continue
        row=json.loads(line)
        msgs=row["messages"]
        if len(msgs)!=3 or msgs[0]["role"]!="system" or msgs[1]["role"]!="user" or msgs[2]["role"]!="assistant":
            raise RuntimeError(f"Invalid chat record at {path}:{line_no}")
        prompt=tok.apply_chat_template(
            [{"role":"system","content":msgs[0]["content"]},msgs[1]],
            tokenize=False,add_generation_prompt=True
        )
        completion=msgs[2]["content"]+"<|im_end|>"
        rows.append({"prompt":prompt,"completion":completion})
    return Dataset.from_list(rows)

train=load_records(TRAIN_FILE)
valid=load_records(VALID_FILE)
print("TRAIN",len(train),"VALID",len(valid),"MAX_SEQ",SEQ,flush=True)

args=SFTConfig(
    output_dir=str(OUT),
    max_length=SEQ,packing=False,completion_only_loss=True,
    per_device_train_batch_size=1,per_device_eval_batch_size=1,
    gradient_accumulation_steps=8,num_train_epochs=1,
    learning_rate=1.0e-5,lr_scheduler_type="cosine",warmup_ratio=0.05,
    optim="adamw_8bit",weight_decay=0.01,
    bf16=True,fp16=False,gradient_checkpointing=True,
    logging_steps=5,save_strategy="epoch",save_total_limit=1,
    eval_strategy="epoch",report_to="none",
    seed=20261214,data_seed=20261214,
    dataloader_num_workers=0,dataset_num_proc=1,
    max_grad_norm=0.3
)
trainer=SFTTrainer(
    model=model,args=args,train_dataset=train,
    eval_dataset=valid,processing_class=tok
)
start=time.time()
train_result=trainer.train()
eval_metrics=trainer.evaluate()
print("TRAIN_METRICS",json.dumps(train_result.metrics,ensure_ascii=False),flush=True)
print("EVAL_METRICS",json.dumps(eval_metrics,ensure_ascii=False),flush=True)

model.save_pretrained(str(ADAPTER))
tok.save_pretrained(str(ADAPTER))
metrics={
    "base_model":BASE_MODEL,
    "dataset_train":len(train),
    "dataset_validation":len(valid),
    "dataset_file":str(TRAIN_FILE),
    "validation_file":str(VALID_FILE),
    "system_prompt_uniform":True,
    "system_prompt_chars":len(json.loads(TRAIN_FILE.read_text(encoding="utf-8").splitlines()[0])["messages"][0]["content"]),
    "epochs":1,"sequence_length":SEQ,"lora_rank":8,"lora_alpha":16,
    "learning_rate":1e-5,"completion_only_loss":True,
    "gpu":gpu,"elapsed_seconds":round(time.time()-start,2),
    "train_metrics":train_result.metrics,
    "eval_metrics":eval_metrics
}
(ADAPTER/"training_metrics.json").write_text(
    json.dumps(metrics,ensure_ascii=False,indent=2),encoding="utf-8"
)
print("TRAINING_V4_COMPLETE",json.dumps(metrics,ensure_ascii=False),flush=True)