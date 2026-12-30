param(
    [Parameter(Mandatory=$true)][string]$Executable
)
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path $Executable).Path
$appRoot = Split-Path $exe -Parent
$config = Join-Path $appRoot 'config\rdlit.toml'
$backup = [System.IO.File]::ReadAllText($config)
$utf8 = [System.Text.Encoding]::UTF8
$tempRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("RDLIT AI E2E " + [guid]::NewGuid().ToString('N'))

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
        throw 'RDLIT integration test exceeded five minutes.'
    }
    $stdout = $stdoutTask.Result
    $stderr = $stderrTask.Result
    if ($process.ExitCode -ne 0) { throw ("RDLIT exited " + $process.ExitCode + ". STDERR: " + $stderr + " STDOUT: " + $stdout) }
    return $stdout
}

try {
    $tags = Invoke-RestMethod -Uri 'http://127.0.0.1:11434/api/tags' -TimeoutSec 5
    if (@($tags.models | Where-Object { $_.name -eq 'rdlit-extractor:0.1.7' }).Count -ne 1) {
        throw 'The RDLIT local model is not available in Ollama.'
    }

    $out1 = Invoke-Rdlit @(
        (':storage set "{0}"' -f $tempRoot),
        'He conocido a Alexia',
        'Alexia tiene 14 años y nació el 24 de octubre de 2012',
        'Alexia es de Ecuador',
        ':quit'
    )
    if ($out1 -notmatch '\[AI PROCESSED\]') { throw ("First/second capture did not report AI processing. Output: " + $out1) }

    $personsRoot = Join-Path $tempRoot 'Personas'
    $profiles = @(Get-ChildItem -LiteralPath $personsRoot -Directory)
    if ($profiles.Count -ne 1) { Write-Output "AI FIRST RUN OUTPUT:"; Write-Output $out1; throw ("Expected one Alexia profile, got " + $profiles.Count + ".") }
    $profileDir = $profiles[0].FullName
    $profileIdLine = Get-Content -LiteralPath (Join-Path $profileDir 'profile.meta.txt') | Where-Object { $_ -like 'id=*' } | Select-Object -First 1
    $profileId = $profileIdLine.Substring(3)
    $profileText = [System.IO.File]::ReadAllText((Join-Path $profileDir 'profile.meta.txt'), $utf8)
    if ($profileText -notmatch '(?m)^name=Alexia$') { throw ("Expected profile name Alexia. Profile: " + $profileText) }

    $visibleProfile = [System.IO.File]::ReadAllText((Join-Path $profileDir 'profile.txt'), $utf8)
    if ($visibleProfile -notmatch '(?m)^Full Name: Alexia$' -or
        $visibleProfile -notmatch '(?m)^Age: 14 años$' -or
        $visibleProfile -notmatch '(?m)^Birth Date: 2012-10-24$' -or
        $visibleProfile -notmatch '(?m)^Origin Country: Ecuador$') { throw ("profile.txt did not contain the plain-text AI facts. Dossier: " + $visibleProfile + " APP OUTPUT: " + $out1) }
    if (Test-Path -LiteralPath (Join-Path $profileDir 'dossier.template.txt')) { throw 'A fixed dossier template still exists.' }
    # The first capture only introduces the person; it must still be linked to
    # the exact immutable Raw Data input, independently of editable notes.
    $sourceDirectory = Join-Path $profileDir 'sources'
    if (-not (Test-Path -LiteralPath $sourceDirectory -PathType Container)) {
        throw 'Dedicated profile-source provenance was not preserved.'
    }
    $sourceFiles = @(Get-ChildItem -LiteralPath $sourceDirectory -File -Filter '*.txt')
    if ($sourceFiles.Count -ne 1) {
        throw ("Expected exactly one contact-introduction source link, got " + $sourceFiles.Count + ".")
    }
    $sourceRecord = [System.IO.File]::ReadAllText($sourceFiles[0].FullName, $utf8)
    if ($sourceRecord -notmatch '(?m)^RDLIT_PROFILE_SOURCE_V1$' -or
        $sourceRecord -notmatch '(?m)^source_type=contact_introduction$') {
        throw ("Malformed contact-introduction source record: " + $sourceRecord)
    }
    $sourceIdMatch = [regex]::Match($sourceRecord, '(?m)^raw_input_id=(I-[0-9-]+)$')
    $sourceShaMatch = [regex]::Match($sourceRecord, '(?m)^source_sha256=([0-9a-f]{64})$')
    $evidenceMatch = [regex]::Match($sourceRecord, '(?m)^evidence_hex=([0-9a-f]+)$')
    if (-not $sourceIdMatch.Success -or -not $sourceShaMatch.Success -or -not $evidenceMatch.Success) {
        throw 'Contact-introduction source record is missing its ID, SHA-256 or exact evidence.'
    }
    $sourceId = $sourceIdMatch.Groups[1].Value
    if ($sourceFiles[0].BaseName -cne $sourceId) {
        throw 'Contact-introduction source filename does not match its Raw Data ID.'
    }
    $rawSourceDirectory = Join-Path $tempRoot ('Raw Data\Inbox\' + $sourceId)
    $rawOriginal = Join-Path $rawSourceDirectory 'original.txt'
    $rawManifest = Join-Path $rawSourceDirectory 'manifest.txt'
    if (-not (Test-Path -LiteralPath $rawOriginal) -or -not (Test-Path -LiteralPath $rawManifest)) {
        throw 'The profile source link points to a missing Raw Data input.'
    }
    $rawOriginalText = [System.IO.File]::ReadAllText($rawOriginal, $utf8)
    if ($rawOriginalText -cne 'He conocido a Alexia') {
        throw ("Profile introduction link resolved to unexpected Raw Data text: " + $rawOriginalText)
    }
    $rawSha = (Get-FileHash -LiteralPath $rawOriginal -Algorithm SHA256).Hash.ToLowerInvariant()
    $rawManifestText = [System.IO.File]::ReadAllText($rawManifest, $utf8)
    if ($sourceShaMatch.Groups[1].Value -cne $rawSha -or
        $rawManifestText -notmatch ("(?m)^original_sha256=" + [regex]::Escape($rawSha) + '$')) {
        throw 'The profile source SHA-256 does not match the immutable Raw Data original and manifest.'
    }
    $evidenceHex = $evidenceMatch.Groups[1].Value
    if (($evidenceHex.Length % 2) -ne 0) { throw 'Stored contact-introduction evidence has an invalid hex length.' }
    $evidenceBytes = New-Object byte[] ($evidenceHex.Length / 2)
    for ($i = 0; $i -lt $evidenceBytes.Length; $i++) {
        $evidenceBytes[$i] = [Convert]::ToByte($evidenceHex.Substring($i * 2, 2), 16)
    }
    $evidenceText = $utf8.GetString($evidenceBytes)
    if ($evidenceText -cne $rawOriginalText) {
        throw 'Stored source evidence is not an exact match for the linked Raw Data original.'
    }
    if ($visibleProfile -match '(?m)^source_events=') {
        throw "Internal source-event counts must not be mixed into the person's attribute list."
    }
    $birthFile = Join-Path $profileDir 'facts\birth_date.txt'
    $originFile = Join-Path $profileDir 'facts\origin_country.txt'
    if (-not (Test-Path -LiteralPath $birthFile)) { throw ("birth_date fact file was not created. App output: " + $out1) }
    if (-not (Test-Path -LiteralPath $originFile)) { throw 'origin_country fact file was not created.' }
    $birthText = [System.IO.File]::ReadAllText($birthFile, $utf8)
    $originText = [System.IO.File]::ReadAllText($originFile, $utf8)
    if ($birthText -notmatch '(?m)^value=2012-10-24$') { throw ("Incorrect birth date fact: " + $birthText) }
    if ($originText -notmatch '(?m)^value=Ecuador$') { throw ("Incorrect origin country fact: " + $originText) }

    $out2 = Invoke-Rdlit @(
        (':storage set "{0}"' -f $tempRoot),
        (':person show {0}' -f $profileId),
        ':quit'
    )
    if ($out2 -notmatch 'Alexia') { throw ("Alexia was not found after restarting RDLIT. Output: " + $out2) }
    if (-not $out2.Contains('Age: 14 años')) {
        throw ("Explicitly stated age was not displayed after restart. Output: " + $out2)
    }
    if (-not $out2.Contains('Origin Country: Ecuador')) {
        throw ("Origin country was not displayed after restart. Output: " + $out2)
    }

    $out3 = Invoke-Rdlit @(
        (':storage set "{0}"' -f $tempRoot),
        'Alexia nació el 04/05/2012',
        ':quit'
    )
    $birthAfter = [System.IO.File]::ReadAllText($birthFile, $utf8)
    if ($birthAfter -notmatch '(?m)^value=2012-10-24$') { throw 'Ambiguous date overwrote the verified birth date.' }
    if ($birthAfter -notmatch 'source_sha256=') { throw 'Birth-date provenance metadata is missing.' }

    # A negated origin statement must not overwrite the previously verified country.
    $out4 = Invoke-Rdlit @(
        (':storage set "{0}"' -f $tempRoot),
        'Alexia no es de Ecuador',
        ':quit'
    )
    $originAfterNegation = [System.IO.File]::ReadAllText($originFile, $utf8)
    if ($originAfterNegation -notmatch '(?m)^value=Ecuador$') {
        throw 'A negated origin claim overwrote the verified country.'
    }

    # Multiple explicit birth dates for the same person are contradictory.
    $out5 = Invoke-Rdlit @(
        (':storage set "{0}"' -f $tempRoot),
        'Alexia nació el 24 de octubre de 2012 y también el 25 de octubre de 2012',
        ':quit'
    )
    $birthAfterConflict = [System.IO.File]::ReadAllText($birthFile, $utf8)
    if ($birthAfterConflict -notmatch '(?m)^value=2012-10-24$') {
        throw 'Conflicting birth dates overwrote the previously verified date.'
    }

    $rawInbox = Join-Path $tempRoot 'Raw Data\Inbox'
    $rawEntries = @(Get-ChildItem -LiteralPath $rawInbox -Directory)
    if ($rawEntries.Count -ne 6) { throw ("Expected five preserved raw originals, got " + $rawEntries.Count + ".") }
    $ambiguousManifest = $null
    $conflictingManifest = $null
    $ambiguousId = $null
    $conflictingId = $null
    foreach ($entry in $rawEntries) {
        $manifestPath = Join-Path $entry.FullName 'manifest.txt'
        $originalPath = Join-Path $entry.FullName 'original.txt'
        $manifest = [System.IO.File]::ReadAllText($manifestPath, $utf8)
        $originalBytes = [System.IO.File]::ReadAllBytes($originalPath)
        $sha = [System.Security.Cryptography.SHA256]::Create()
        try {
            $hashBytes = $sha.ComputeHash($originalBytes)
        } finally { $sha.Dispose() }
        $actualHash = [System.BitConverter]::ToString($hashBytes).Replace('-', '').ToLowerInvariant()
        if ($manifest -notmatch "(?m)^original_sha256=$([regex]::Escape($actualHash))$") {
            throw ("Raw source SHA-256 mismatch in " + $entry.Name + ".")
        }
        $original = $utf8.GetString($originalBytes)
        if ($original -ceq 'Alexia nació el 04/05/2012') {
            $ambiguousManifest = $manifest
            $ambiguousId = $entry.Name
        }
        if ($original -ceq 'Alexia nació el 24 de octubre de 2012 y también el 25 de octubre de 2012') {
            $conflictingManifest = $manifest
            $conflictingId = $entry.Name
        }
    }
    if (-not $ambiguousManifest) { throw 'Ambiguous raw original was not preserved byte-for-byte.' }
    if ($ambiguousManifest -notmatch '(?m)^processing_state=needs_review$') {
        throw ("Ambiguous date should be needs_review, manifest was: " + $ambiguousManifest)
    }
    if (-not $conflictingManifest -or $conflictingManifest -notmatch '(?m)^processing_state=needs_review$') {
        throw 'Conflicting birth dates were not sent to needs_review.'
    }

    $reviewOutput = Invoke-Rdlit @(
        (':storage set "{0}"' -f $tempRoot),
        ':review list',
        (':review show {0}' -f $ambiguousId),
        ':quit'
    )
    if ($reviewOutput -notmatch 'AI REVIEW QUEUE') { throw 'The review queue list command did not work.' }
    if ($reviewOutput -notmatch 'AI REVIEW ITEM') { throw 'The review show command did not work.' }
    if ($reviewOutput -notmatch 'Source integrity:\s+VERIFIED') { throw 'The review item did not verify its source SHA-256.' }
    if ($reviewOutput -notmatch 'EXACT SOURCE SUBSTRING') { throw 'The review item did not verify its evidence against the original.' }

    Write-Output 'AI APP INTEGRATION PASSED: UTF-8 facts + contact-introduction source link + exact Raw Data ID/SHA-256/evidence verification + idempotent dossier provenance + incremental update + restart + date/negation safeguards + review CLI.'
}
finally {
    [System.IO.File]::WriteAllText($config, $backup, [System.Text.UTF8Encoding]::new($false))
    if (Test-Path -LiteralPath $tempRoot) { Remove-Item -LiteralPath $tempRoot -Recurse -Force }
}