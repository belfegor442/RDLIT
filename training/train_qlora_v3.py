import json, os, time, torch
from pathlib import Path
from datasets import Dataset
from unsloth import FastLanguageModel
from trl import SFTConfig, SFTTrainer

ROOT = Path("D:/NorthAssembly/RDLIT/training")
MODEL = "Qwen/Qwen3-4B-Instruct-2507"
SEQ = 768
OUT = ROOT / "outputs" / "rdlit-qwen3-4b-qlora-v3"
ADAPTER = ROOT / "adapters" / "rdlit-qwen3-4b-qlora-v3"
TRAIN_FILE = ROOT / "dataset" / "train-v3.jsonl"
VALID_FILE = ROOT / "dataset" / "validation.jsonl"
OUT.mkdir(parents=True, exist_ok=True)
ADAPTER.mkdir(parents=True, exist_ok=True)

if not torch.cuda.is_available():
    raise RuntimeError("CUDA unavailable; refusing CPU training")
print("GPU", torch.cuda.get_device_name(0),
      "VRAM_GB", round(torch.cuda.get_device_properties(0).total_memory / 1024**3, 2),
      flush=True)

model, tok = FastLanguageModel.from_pretrained(
    model_name=MODEL, max_seq_length=SEQ, dtype=torch.bfloat16, load_in_4bit=True
)
model = FastLanguageModel.get_peft_model(
    model, r=8,
    target_modules=["q_proj", "k_proj", "v_proj", "o_proj", "gate_proj", "up_proj", "down_proj"],
    lora_alpha=16, lora_dropout=0, bias="none",
    use_gradient_checkpointing="unsloth", random_state=20261213,
    max_seq_length=SEQ
)

def load_records(path):
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        row = json.loads(line)
        msgs = row["messages"]
        system = msgs[0]["content"]
        extra_rule = (" Regla crítica de atribución: 'nació en X' solo declara lugar de nacimiento y NUNCA demuestra "
                      "origin_country. Solo extrae origin_country cuando una cláusula independiente diga explícitamente "
                      "que esa misma persona es de, procede de, proviene de o es originaria de un país.")
        if "NUNCA demuestra origin_country" not in system:
            system += extra_rule
        system += " No incluyas razonamiento, etiquetas <think> ni llamadas a herramientas. La respuesta debe comenzar directamente con un objeto JSON."
        prompt_msgs = [{"role": "system", "content": system}, msgs[1]]
        prompt = tok.apply_chat_template(prompt_msgs, tokenize=False, add_generation_prompt=True)
        completion = msgs[2]["content"] + "<|im_end|>"
        rows.append({"prompt": prompt, "completion": completion})
    return Dataset.from_list(rows)

train = load_records(TRAIN_FILE)
valid = load_records(VALID_FILE)
print("TRAIN", len(train), "VALID", len(valid), "PROMPT_TAIL", repr(train[0]["prompt"][-180:]), flush=True)

args = SFTConfig(
    output_dir=str(OUT),
    max_length=SEQ, packing=False, completion_only_loss=True,
    per_device_train_batch_size=1, per_device_eval_batch_size=1,
    gradient_accumulation_steps=8, num_train_epochs=1,
    learning_rate=5.0e-6, lr_scheduler_type="cosine", warmup_ratio=0.05,
    optim="adamw_8bit", weight_decay=0.01,
    bf16=True, fp16=False, gradient_checkpointing=True,
    logging_steps=5, save_strategy="epoch", save_total_limit=1,
    eval_strategy="epoch", report_to="none",
    seed=20261213, data_seed=20261213,
    dataloader_num_workers=0, dataset_num_proc=1, max_grad_norm=0.3
)

trainer = SFTTrainer(
    model=model, args=args, train_dataset=train,
    eval_dataset=valid, processing_class=tok
)
start = time.time()
result = trainer.train()
print("TRAIN_METRICS", json.dumps(result.metrics, ensure_ascii=False), flush=True)
model.save_pretrained(str(ADAPTER))
tok.save_pretrained(str(ADAPTER))
metrics = {
    "model": MODEL, "dataset_train": len(train), "dataset_validation": len(valid),
    "source_train_examples_original": 1350, "source_train_unique_examples": len(train) - 115, "duplicate_examples_removed": 27, "added_hard_examples": 115,
    "sequence_length": SEQ, "epochs": 1, "lora_rank": 8,
    "learning_rate": 5e-6, "completion_only_loss": True,
    "gpu": torch.cuda.get_device_name(0),
    "elapsed_seconds": round(time.time() - start, 2),
    "train_metrics": result.metrics
}
(ADAPTER / "training_metrics.json").write_text(
    json.dumps(metrics, ensure_ascii=False, indent=2), encoding="utf-8"
)
print("TRAINING_V3_COMPLETE", json.dumps(metrics, ensure_ascii=False), flush=True)