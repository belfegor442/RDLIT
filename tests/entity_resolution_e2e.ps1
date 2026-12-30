param(
    [Parameter(Mandatory=$true)][string]$Executable
)
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path $Executable).Path
$appRoot = Split-Path $exe -Parent
$config = Join-Path $appRoot 'config\rdlit.toml'
$configBackup = [System.IO.File]::ReadAllBytes($config)
$utf8 = [System.Text.Encoding]::UTF8
$tempRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("RDLIT Entity Resolution " + [guid]::NewGuid().ToString('N'))

function Invoke-Rdlit([string[]]$Commands) {
    $psi = [System.Diagnostics.ProcessStartInfo]::new()
    $psi.FileName = $exe
    $psi.WorkingDirectory = $appRoot
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardInput = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = $utf8
    $psi.StandardErrorEncoding = $utf8
    $inputEncodingProperty = $psi.GetType().GetProperty('StandardInputEncoding')
    if ($inputEncodingProperty) { $inputEncodingProperty.SetValue($psi, $utf8, $null) }
    $process = [System.Diagnostics.Process]::new()
    $process.StartInfo = $psi
    if (-not $process.Start()) { throw 'Could not start RDLIT.' }
    foreach ($command in $Commands) {
        $bytes = $utf8.GetBytes($command + [Environment]::NewLine)
        $process.StandardInput.BaseStream.Write($bytes, 0, $bytes.Length)
    }
    $process.StandardInput.BaseStream.Flush()
    $process.StandardInput.Close()
    $stdoutTask = $process.StandardOutput.ReadToEndAsync()
    $stderrTask = $process.StandardError.ReadToEndAsync()
    if (-not $process.WaitForExit(300000)) {
        $process.Kill()
        throw 'Entity-resolution test exceeded five minutes.'
    }
    $stdout = $stdoutTask.Result
    $stderr = $stderrTask.Result
    if ($process.ExitCode -ne 0) {
        throw ("RDLIT exited " + $process.ExitCode + ". STDERR: " + $stderr + " STDOUT: " + $stdout)
    }
    return $stdout
}

try {
    $tags = Invoke-RestMethod -Uri 'http://127.0.0.1:11434/api/tags' -TimeoutSec 5
    if (@($tags.models | Where-Object { $_.name -eq 'rdlit-extractor:0.1.7' }).Count -ne 1) {
        throw 'The RDLIT local model is not available in Ollama.'
    }

    $output = Invoke-Rdlit @(
        (':storage set "{0}"' -f $tempRoot),
        'He conocido a José',
        'He conocido a Jose',
        ':quit'
    )

    $personsRoot = Join-Path $tempRoot 'Personas'
    $profiles = @(Get-ChildItem -LiteralPath $personsRoot -Directory)
    if ($profiles.Count -ne 1) {
        throw ("Expected one profile after an accent-only name variation; got " + $profiles.Count + ". Output: " + $output)
    }
    $metadata = [System.IO.File]::ReadAllText((Join-Path $profiles[0].FullName 'profile.meta.txt'), $utf8)
    if ($metadata -notmatch '(?m)^name=José$') {
        throw ("Original accented profile was not preserved: " + $metadata)
    }

    $rawRoot = Join-Path $tempRoot 'Raw Data\Inbox'
    $rawInputs = @(Get-ChildItem -LiteralPath $rawRoot -Directory | Sort-Object LastWriteTime)
    if ($rawInputs.Count -ne 2) {
        throw ("Expected both immutable Raw Data inputs to remain; got " + $rawInputs.Count)
    }
    $secondInputId = $rawInputs[-1].Name
    $reviewFile = Join-Path $tempRoot ("Registro\AI Review\" + $secondInputId + '.txt')
    if (-not (Test-Path -LiteralPath $reviewFile)) {
        throw 'Accent-only duplicate candidate was not routed to AI Review.'
    }
    $review = [System.IO.File]::ReadAllText($reviewFile, $utf8)
    if ($review -notmatch 'Possible duplicate contact' -or
        $review -notmatch 'José' -or $review -notmatch 'Jose') {
        throw ("AI Review does not explain the duplicate candidate: " + $review)
    }

    Write-Output 'ENTITY RESOLUTION E2E PASSED'
    Write-Output 'Original profile preserved: José'
    Write-Output 'Accent-only candidate: Jose -> AI Review'
    Write-Output 'No automatic merge and no duplicate profile created.'
}
finally {
    [System.IO.File]::WriteAllBytes($config, $configBackup)
    if (Test-Path -LiteralPath $tempRoot) {
        Remove-Item -LiteralPath $tempRoot -Recurse -Force
    }
}