param([string]$Destination = 'C:\dev\sourcemod-project\PickupsSchema')
$ErrorActionPreference = 'Stop'
$sourceRoot = [IO.Path]::GetFullPath((Split-Path $PSScriptRoot -Parent))
$targetRoot = [IO.Path]::GetFullPath($Destination)
if ($targetRoot -ne 'C:\dev\sourcemod-project\PickupsSchema') {
    throw 'This publish script is restricted to the user-requested project directory.'
}
if ($sourceRoot -eq $targetRoot) { throw 'Source and destination must differ.' }
$files = @()
foreach ($relative in @('README.md', 'CMakeLists.txt', '.gitignore')) {
    $files += Get-Item -LiteralPath (Join-Path $sourceRoot $relative)
}
foreach ($relative in @('Extension','Pawn','gamedata','tests','tools','diagnostics','build\package','build\package-debug')) {
    $files += Get-ChildItem -LiteralPath (Join-Path $sourceRoot $relative) -File -Recurse |
        Where-Object { $_.FullName -notmatch '[\\/]__pycache__[\\/]' }
}
foreach ($relative in @('build\build.log','build\build-debug.log','build\binary-audit.json','build\signatures.json')) {
    $files += Get-Item -LiteralPath (Join-Path $sourceRoot $relative)
}
$backupRoot = Join-Path $targetRoot 'backups\before-pickups-schema-1.0.0'
$manifest = @()
foreach ($file in $files) {
    $relative = $file.FullName.Substring($sourceRoot.Length + 1)
    $target = Join-Path $targetRoot $relative
    $digest = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
    if (Test-Path -LiteralPath $target) {
        $oldDigest = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash
        if ($oldDigest -ne $digest) {
            $backup = Join-Path $backupRoot $relative
            if (!(Test-Path -LiteralPath $backup)) {
                New-Item -ItemType Directory -Force -Path (Split-Path $backup -Parent) | Out-Null
                Copy-Item -LiteralPath $target -Destination $backup
            }
        }
    }
    New-Item -ItemType Directory -Force -Path (Split-Path $target -Parent) | Out-Null
    Copy-Item -LiteralPath $file.FullName -Destination $target -Force
    if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $digest) {
        throw "Published file hash mismatch: $relative"
    }
    $manifest += [pscustomobject]@{path=$relative;sha256=$digest;bytes=$file.Length}
}
$manifest | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $targetRoot 'build\published-files.json') -Encoding utf8
Write-Output "Published and hash-verified $($files.Count) files to $targetRoot"
Write-Output "Existing changed files preserved under $backupRoot"
