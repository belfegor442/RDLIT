param(
    [Parameter(Mandatory=$true)][string]$Executable
)
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path $Executable).Path
$appRoot = Split-Path $exe -Parent
$config = Join-Path $appRoot 'config\rdlit.toml'
$backup = [System.IO.File]::ReadAllText($config)
$utf8 = [System.Text.Encoding]::UTF8
$tempRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("RDLIT Dossier Attributes " + [guid]::NewGuid().ToString('N'))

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
        $inputBytes = $utf8.GetBytes($command + [Environment]::NewLine)
        $process.StandardInput.BaseStream.Write($inputBytes, 0, $inputBytes.Length)
    }
    $process.StandardInput.BaseStream.Flush()
    $process.StandardInput.Close()
    $stdoutTask = $process.StandardOutput.ReadToEndAsync()
    $stderrTask = $process.StandardError.ReadToEndAsync()
    if (-not $process.WaitForExit(300000)) {
        $process.Kill()
        throw 'RDLIT attribute test exceeded five minutes.'
    }
    $stdout = $stdoutTask.Result
    $stderr = $stderrTask.Result
    if ($process.ExitCode -ne 0) { throw ("RDLIT exited " + $process.ExitCode + ". STDERR: " + $stderr + " STDOUT: " + $stdout) }
    return $stdout
}

function Get-FactValue([string]$ProfileDir, [string]$Field) {
    $path = Join-Path $ProfileDir ("facts\" + $Field + ".txt")
    if (-not (Test-Path -LiteralPath $path)) { return '' }
    $line = Get-Content -LiteralPath $path -Encoding UTF8 | Where-Object { $_ -like 'value=*' } | Select-Object -First 1
    if (-not $line) { return '' }
    return $line.Substring(6)
}

try {
    $tags = Invoke-RestMethod -Uri 'http://127.0.0.1:11434/api/tags' -TimeoutSec 5
    if (@($tags.models | Where-Object { $_.name -eq 'rdlit-extractor:0.1.7' }).Count -ne 1) {
        throw 'The RDLIT local model is not available in Ollama.'
    }

    $commands = @(
        (':storage set "{0}"' -f $tempRoot),
        'He conocido a Elena Synthetic',
        'Elena Synthetic tiene 28 años y nació el 17 de febrero de 1998',
        'Elena Synthetic es de España',
        'Elena Synthetic usa el teléfono +34 600 000 001 y el correo elena@example.invalid',
        'Elena Synthetic usa Instagram @elena.synthetic y TikTok @elena.demo',
        'Elena Synthetic es mujer',
        'A Elena Synthetic le gusta el ajedrez y disfruta del ciclismo',
        'Elena Synthetic prefiere el café sin azúcar y no le gusta la menta',
        'Elena Synthetic es organizada, paciente y comunicativa',
        'Elena Synthetic es amiga de Bruno',
        'Elena Synthetic suele estudiar por la tarde y corre los domingos',
        'Elena Synthetic tiene una licencia de radioaficionado de clase A',
        'La fortaleza de Elena Synthetic es la disciplina y su debilidad es la impaciencia',
        'Password: SYNTHETIC_SECRET_DO_NOT_STORE_987654',
        ':quit'
    )
    $output = Invoke-Rdlit $commands

    $personsRoot = Join-Path $tempRoot 'Personas'
    $profiles = @(Get-ChildItem -LiteralPath $personsRoot -Directory)
    if ($profiles.Count -ne 1) {
        throw ("Expected exactly one profile; got " + $profiles.Count + ". RDLIT output: " + $output)
    }
    $profileDir = $profiles[0].FullName
    $metadata = [System.IO.File]::ReadAllText((Join-Path $profileDir 'profile.meta.txt'), $utf8)
    if ($metadata -notmatch '(?m)^name=Elena Synthetic$') { throw ("Wrong profile identity: " + $metadata) }

    $expected = [ordered]@{
        birth_date = '1998-02-17'
        age = '28 años'
        origin_country = 'España'
        sex = 'mujer'
        phone = '+34 600 000 001'
        email = 'elena@example.invalid'
        instagram = '@elena.synthetic'
        tiktok = '@elena.demo'
        personality_traits = 'organizada'
        hobbies = 'ajedrez'
        preferences = 'café sin azúcar'
        dislikes = 'menta'
        friend_relationship = 'Bruno'
        strengths = 'disciplina'
        weaknesses = 'impaciencia'
    }

    $actual = [ordered]@{}
    foreach ($field in $expected.Keys) {
        $actual[$field] = Get-FactValue $profileDir $field
    }

    $missing = @()
    foreach ($field in $expected.Keys) {
        if ([string]::IsNullOrWhiteSpace($actual[$field]) -or
            $actual[$field].IndexOf($expected[$field], [StringComparison]::OrdinalIgnoreCase) -lt 0) {
            $missing += $field
        }
    }

    $dossier = [System.IO.File]::ReadAllText((Join-Path $profileDir 'profile.txt'), $utf8)
    if ($dossier -notmatch '(?m)^Full Name: Elena Synthetic$' -or
        $dossier -notmatch '(?m)^Age: 28 años$' -or
        $dossier -notmatch '(?m)^Birth Date: 1998-02-17$') { throw 'Plain-text dossier is missing the identity, explicit age or birth date.' }
    if (Test-Path -LiteralPath (Join-Path $profileDir 'dossier.template.txt')) {
        throw 'A fixed dossier template was created; new profiles must grow from observed facts.'
    }
    if ($dossier -match '(?m)^\[' -or $dossier -match '(?m)^\w+=') {
        throw 'Dossier still contains fixed sections or machine-oriented key=value fields.'
    }

    # Verify open-vocabulary facts survive storage and dossier rendering.
    $knownFields = @(
        'preferred_name','age','birth_date','sex','phone','email','origin_country','location',
        'instagram','tiktok','x','facebook','linkedin','other_social','relationships',
        'family_relationship','friend_relationship','partner_relationship',
        'professional_relationship','personality_traits','communication_style',
        'strengths','weaknesses','hobbies','likes','dislikes','preferences',
        'behavior_patterns','routines','recurring_events','notes','important_dates'
    )
    $factsDirectory = Join-Path $profileDir 'facts'
    foreach ($derivedField in @('age_years','current_age','years_old')) {
        if (Test-Path -LiteralPath (Join-Path $factsDirectory ($derivedField + '.txt'))) {
            throw ("Derived age field was persisted instead of being calculated: " + $derivedField)
        }
    }
    $additionalFiles = @(Get-ChildItem -LiteralPath $factsDirectory -File -Filter '*.txt' |
        Where-Object { $knownFields -notcontains $_.BaseName })
    if ($additionalFiles.Count -lt 1) {
        throw 'No open-vocabulary attribute was persisted; dynamic field extraction is not verified.'
    }
    if ($dossier -match '(?m)^\[ADDITIONAL_ATTRIBUTES\]$') {
        throw 'Dossier must remain a flat Field: Value list without category sections.'
    }
    $additionalAttributes = @()
    foreach ($factFile in $additionalFiles) {
        if ($factFile.BaseName -notmatch '^[a-z][a-z0-9]*(?:_[a-z0-9]+)*$' -or
            $factFile.BaseName.Length -gt 63) {
            throw ("Unsafe dynamic field identifier was persisted: " + $factFile.BaseName)
        }
        $dynamicValue = Get-FactValue $profileDir $factFile.BaseName
        if ([string]::IsNullOrWhiteSpace($dynamicValue)) {
            throw ("Dynamic field has no readable value: " + $factFile.BaseName)
        }
        $label = [Globalization.CultureInfo]::InvariantCulture.TextInfo.ToTitleCase(($factFile.BaseName -replace '_', ' '))
        $expectedLine = $label + ': ' + $dynamicValue
        if ($dossier.IndexOf($expectedLine, [StringComparison]::Ordinal) -lt 0) {
            throw ("Dynamic field is missing from the rendered dossier: " + $expectedLine)
        }
        $additionalAttributes += $expectedLine
    }

    $rawInbox = Join-Path $tempRoot 'Raw Data\Inbox'
    $rawEntries = @(Get-ChildItem -LiteralPath $rawInbox -Directory)
    $secretHits = @()
    foreach ($entry in $rawEntries) {
        foreach ($fileName in @('original.txt','context.txt')) {
            $rawFile = Join-Path $entry.FullName $fileName
            if (Test-Path -LiteralPath $rawFile) {
                $stored = [System.IO.File]::ReadAllText($rawFile, $utf8)
                if ($stored.Contains('SYNTHETIC_SECRET_DO_NOT_STORE_987654')) { $secretHits += $rawFile }
            }
        }
    }
    if ($secretHits.Count -gt 0) { throw ("A synthetic secret reached Raw Data: " + ($secretHits -join ', ')) }

    Write-Output '=== RDLIT 0.6.1 AI ATTRIBUTE AUDIT ==='
    Write-Output ("Profiles: {0}; raw inputs: {1}" -f $profiles.Count, $rawEntries.Count)
    foreach ($field in $expected.Keys) {
        Write-Output ("{0,-24} {1}" -f $field, $actual[$field])
    }
    Write-Output '=== RENDERED PROFILE ==='
    Write-Output $dossier
    Write-Output '=== REDACTION ==='
    $redacted = @($rawEntries | ForEach-Object {
        $manifestText = [System.IO.File]::ReadAllText((Join-Path $_.FullName 'manifest.txt'), $utf8)
        if ($manifestText -match '(?m)^redaction_count=([1-9][0-9]*)$') { $_.Name }
    })
    if ($redacted.Count -ne 1) { throw ("Expected one redacted raw input; got " + $redacted.Count) }
    Write-Output ("Secret redaction verified in raw input: " + $redacted[0])

    if ($missing.Count -gt 0) {
        throw ("Missing/incorrect model-extracted attributes: " + ($missing -join ', ') + ". Full RDLIT output: " + $output)
    }
    Write-Output 'AI DOSSIER ATTRIBUTE TEST PASSED.'
}
finally {
    [System.IO.File]::WriteAllText($config, $backup, [System.Text.UTF8Encoding]::new($false))
    if (Test-Path -LiteralPath $tempRoot) { Remove-Item -LiteralPath $tempRoot -Recurse -Force }
}