import json, time, hashlib, subprocess
from pathlib import Path
import torch

ROOT = Path(r"D:\NorthAssembly\RDLIT\training")
BASE_MODEL = "Qwen/Qwen3-4B-Instruct-2507"
TRAIN_FILE = ROOT / "dataset" / "train-v6-universal.jsonl"
VALID_FILE = ROOT / "dataset" / "validation-v6-universal.jsonl"
OUT = ROOT / "outputs" / "rdlit-qwen3-4b-qlora-v6-universal"
ADAPTER = ROOT / "adapters" / "rdlit-qwen3-4b-qlora-v6-universal"
SEQ = 768
MIN_FREE_VRAM_GB = 11.0

if not torch.cuda.is_available():
    raise RuntimeError("CUDA unavailable; refusing CPU training")
gpu = torch.cuda.get_device_name(0)
torch_free_bytes, torch_total_bytes = torch.cuda.mem_get_info(0)
torch_free_vram_gb = torch_free_bytes / (1024 ** 3)
torch_total_vram_gb = torch_total_bytes / (1024 ** 3)

# On Windows/WDDM, CUDA's mem_get_info may not include allocations made by
# graphics applications. Use nvidia-smi's global free-memory value for gating.
smi = subprocess.run(
    ["nvidia-smi", "--query-gpu=memory.free,memory.total",
     "--format=csv,noheader,nounits"],
    check=True, capture_output=True, text=True, timeout=10
)
smi_line = next((line for line in smi.stdout.splitlines() if line.strip()), "")
smi_values = [value.strip() for value in smi_line.split(",")]
if len(smi_values) != 2 or not all(value.isdigit() for value in smi_values):
    raise RuntimeError("Could not parse global NVIDIA-SMI VRAM telemetry; refusing training.")
smi_free_mib, smi_total_mib = map(int, smi_values)
free_vram_gb = smi_free_mib / 1024.0
total_vram_gb = smi_total_mib / 1024.0
print("GPU", gpu,
      "NVIDIA_SMI_FREE_GB", round(free_vram_gb, 2),
      "NVIDIA_SMI_TOTAL_GB", round(total_vram_gb, 2),
      "TORCH_REPORTED_FREE_GB", round(torch_free_vram_gb, 2), flush=True)
if free_vram_gb < MIN_FREE_VRAM_GB:
    raise RuntimeError(
        f"GPU VRAM safety guard: V5 requires at least {MIN_FREE_VRAM_GB:.1f} GB "
        f"globally free; nvidia-smi reports only {free_vram_gb:.2f} GB. "
        "No model was loaded."
    )
if "5060 Ti" not in gpu:
    print("WARNING: unexpected GPU", gpu, flush=True)

# Import the training stack only after the VRAM guard passes.
from datasets import Dataset
from unsloth import FastLanguageModel
from trl import SFTConfig, SFTTrainer
from transformers.trainer_utils import get_last_checkpoint

OUT.mkdir(parents=True, exist_ok=True)
ADAPTER.mkdir(parents=True, exist_ok=True)
torch.cuda.reset_peak_memory_stats(0)

def read_rows(path):
    rows = []
    for line_no, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip():
            continue
        row = json.loads(line)
        msgs = row["messages"]
        if len(msgs) != 3 or [m["role"] for m in msgs] != ["system", "user", "assistant"]:
            raise RuntimeError(f"Invalid chat record: {path}:{line_no}")
        rows.append(row)
    return rows

train_rows = read_rows(TRAIN_FILE)
valid_rows = read_rows(VALID_FILE)
train_prompts = {r["messages"][0]["content"] for r in train_rows}
valid_prompts = {r["messages"][0]["content"] for r in valid_rows}
if len(train_prompts) != 1 or train_prompts != valid_prompts:
    raise RuntimeError("Train/validation system prompt mismatch")
train_inputs = [r["messages"][1]["content"] for r in train_rows]
valid_inputs = [r["messages"][1]["content"] for r in valid_rows]
if len(train_inputs) != len(set(train_inputs)):
    raise RuntimeError("Duplicate training inputs")
overlap = set(train_inputs) & set(valid_inputs)
if overlap:
    raise RuntimeError(f"Train/validation leakage: {len(overlap)} inputs")
prompt = next(iter(train_prompts))
prompt_hash = hashlib.sha256(prompt.encode("utf-8")).hexdigest()
print("GPU", gpu, "VRAM_GB", round(torch.cuda.get_device_properties(0).total_memory / 1024**3, 2), flush=True)
print("DATA", json.dumps({
    "train": len(train_rows), "validation": len(valid_rows),
    "system_prompt_chars": len(prompt), "system_prompt_sha256": prompt_hash,
    "train_validation_overlap": 0
}, ensure_ascii=False), flush=True)

model, tok = FastLanguageModel.from_pretrained(
    model_name=BASE_MODEL, max_seq_length=SEQ, dtype=torch.bfloat16, load_in_4bit=True
)
model = FastLanguageModel.get_peft_model(
    model, r=8,
    target_modules=["q_proj", "k_proj", "v_proj", "o_proj", "gate_proj", "up_proj", "down_proj"],
    lora_alpha=16, lora_dropout=0, bias="none",
    use_gradient_checkpointing="unsloth", random_state=20261214,
    max_seq_length=SEQ
)

def to_dataset(rows):
    formatted = []
    for row in rows:
        msgs = row["messages"]
        prompt_text = tok.apply_chat_template(
            [{"role": "system", "content": msgs[0]["content"]}, msgs[1]],
            tokenize=False, add_generation_prompt=True
        )
        completion = msgs[2]["content"] + "<|im_end|>"
        formatted.append({"prompt": prompt_text, "completion": completion})
    return Dataset.from_list(formatted)

train = to_dataset(train_rows)
valid = to_dataset(valid_rows)
args = SFTConfig(
    output_dir=str(OUT),
    max_length=SEQ, packing=False, completion_only_loss=True,
    per_device_train_batch_size=1, per_device_eval_batch_size=1,
    gradient_accumulation_steps=8, num_train_epochs=1,
    learning_rate=1.0e-5, lr_scheduler_type="cosine", warmup_ratio=0.05,
    optim="adamw_8bit", weight_decay=0.01,
    bf16=True, fp16=False, gradient_checkpointing=True,
    logging_steps=5, save_strategy="steps", save_steps=50, save_total_limit=2,
    eval_strategy="epoch", report_to="none",
    seed=20261214, data_seed=20261214,
    dataloader_num_workers=0, dataset_num_proc=1,
    max_grad_norm=0.3
)
trainer = SFTTrainer(
    model=model, args=args, train_dataset=train,
    eval_dataset=valid, processing_class=tok
)
start = time.time()
last_checkpoint = get_last_checkpoint(str(OUT))
print("RESUME_CHECKPOINT", last_checkpoint, flush=True)
train_result = trainer.train(resume_from_checkpoint=last_checkpoint)
eval_metrics = trainer.evaluate()
peak_allocated_gb = torch.cuda.max_memory_allocated(0) / (1024 ** 3)
peak_reserved_gb = torch.cuda.max_memory_reserved(0) / (1024 ** 3)
model.save_pretrained(str(ADAPTER))
tok.save_pretrained(str(ADAPTER))
metrics = {
    "version": "V6_UNIVERSAL",
    "base_model": BASE_MODEL,
    "dataset_train": len(train),
    "dataset_validation": len(valid),
    "dataset_file": str(TRAIN_FILE),
    "validation_file": str(VALID_FILE),
    "system_prompt_uniform": True,
    "system_prompt_chars": len(prompt),
    "system_prompt_sha256": prompt_hash,
    "epochs": 1, "sequence_length": SEQ, "lora_rank": 8, "lora_alpha": 16,
    "learning_rate": 1e-5, "completion_only_loss": True,
    "gpu": gpu, "elapsed_seconds": round(time.time() - start, 2),
    "vram_free_at_start_gb": round(free_vram_gb, 2),
    "vram_total_gb": round(total_vram_gb, 2),
    "torch_reported_free_vram_gb": round(torch_free_vram_gb, 2),
    "torch_reported_total_vram_gb": round(torch_total_vram_gb, 2),
    "vram_peak_allocated_gb": round(peak_allocated_gb, 2),
    "vram_peak_reserved_gb": round(peak_reserved_gb, 2),
    "train_metrics": train_result.metrics,
    "eval_metrics": eval_metrics
}
(ADAPTER / "training_metrics.json").write_text(
    json.dumps(metrics, ensure_ascii=False, indent=2), encoding="utf-8"
)
print("TRAINING_V6_COMPLETE", json.dumps(metrics, ensure_ascii=False), flush=True)