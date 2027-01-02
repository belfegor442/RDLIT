$ErrorActionPreference = 'Stop'

$root = Split-Path $PSScriptRoot -Parent
$ollamaCommand = Get-Command ollama.exe -ErrorAction SilentlyContinue
if (-not $ollamaCommand) { $ollamaCommand = Get-Command ollama -ErrorAction SilentlyContinue }
$ollama = if ($ollamaCommand) { $ollamaCommand.Source } else { Join-Path $env:LOCALAPPDATA 'Programs\Ollama\ollama.exe' }
$promptPath = Join-Path $PSScriptRoot 'RDLIT_SYSTEM_PROMPT.txt'
$modelfile = Join-Path $PSScriptRoot 'Modelfile'
$baseModel = 'qwen3:4b-instruct-2507-q4_K_M'
$modelTag = 'rdlit-extractor:0.1.7'

if (-not (Test-Path -LiteralPath $ollama -PathType Leaf)) {
    throw "Ollama executable not found. Install Ollama and ensure ollama.exe is available on PATH."
}
if (-not (Test-Path -LiteralPath $promptPath -PathType Leaf)) {
    throw "RDLIT system prompt missing: $promptPath"
}

$baseInfo = & $ollama show $baseModel 2>&1
if ($LASTEXITCODE -ne 0) {
    throw "Required local base model '$baseModel' is unavailable. No download is performed."
}

$prompt = [System.IO.File]::ReadAllText($promptPath, [System.Text.Encoding]::UTF8)
if ($prompt -notmatch 'Prompt version: 0\.1\.7' -or
    $prompt -notmatch 'OPEN-VOCABULARY FIELD IDENTIFIERS') {
    throw 'The RDLIT prompt version or dynamic-field policy is inconsistent.'
}

$lines = @(
    "FROM $baseModel"
    'PARAMETER temperature 0'
    'PARAMETER top_p 0.1'
    'PARAMETER top_k 20'
    'PARAMETER num_ctx 4096'
    'PARAMETER num_predict 384'
    'PARAMETER num_thread 8'
    'PARAMETER repeat_penalty 1'
    'SYSTEM """'
    $prompt
    '"""'
)
$content = [string]::Join([Environment]::NewLine, $lines) + [Environment]::NewLine
[System.IO.File]::WriteAllText($modelfile, $content, [System.Text.UTF8Encoding]::new($false))

Write-Output "Modelfile written: $modelfile"
& $ollama create $modelTag -f $modelfile
if ($LASTEXITCODE -ne 0) {
    throw "ollama create failed with exit code $LASTEXITCODE"
}

$available = & $ollama list
if ($LASTEXITCODE -ne 0 -or -not ($available -match [regex]::Escape($modelTag))) {
    throw "The generated model '$modelTag' is not visible in ollama list."
}

Write-Output "RDLIT model created and registered: $modelTag"
& $ollama show $modelTag
if ($LASTEXITCODE -ne 0) {
    throw "The generated model '$modelTag' could not be inspected."
}
