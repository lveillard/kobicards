param(
    [Parameter(Mandatory = $true)]
    [string]$Kobo,
    [string]$PackageRoot = "$PSScriptRoot\..\dist\kobicards"
)

$ErrorActionPreference = "Stop"
$drive = (Resolve-Path -LiteralPath $Kobo).Path.TrimEnd('\')
$source = (Resolve-Path -LiteralPath (Join-Path $PackageRoot ".adds\kobicards")).Path
if (-not (Test-Path -LiteralPath (Join-Path $drive ".kobo") -PathType Container)) {
    throw "Not a mounted Kobo volume: $drive"
}

$adds = Join-Path $drive ".adds"
$target = Join-Path $adds "kobicards"
$stamp = Get-Date -Format "yyyyMMdd-HHmmss-fff"
$incoming = Join-Path $adds ".kobicards-installing-$stamp"
$backup = Join-Path $adds ".kobicards-backup-$stamp"

New-Item -ItemType Directory -Path $adds -Force | Out-Null
Copy-Item -LiteralPath $source -Destination $incoming -Recurse
$sourceHash = (Get-FileHash -LiteralPath (Join-Path $source "kobicards") -Algorithm SHA256).Hash
$copyHash = (Get-FileHash -LiteralPath (Join-Path $incoming "kobicards") -Algorithm SHA256).Hash
if ($sourceHash -ne $copyHash) {
    Remove-Item -LiteralPath $incoming -Recurse -Force
    throw "The copied Kobo binary failed SHA-256 verification."
}

try {
    if (Test-Path -LiteralPath $target) {
        Move-Item -LiteralPath $target -Destination $backup
    }
    Move-Item -LiteralPath $incoming -Destination $target

    $menuDirectory = Join-Path $adds "nm"
    $menuPath = Join-Path $menuDirectory "kobicards"
    New-Item -ItemType Directory -Path $menuDirectory -Force | Out-Null
    $menu = "menu_item:main:Kobicards:cmd_spawn:quiet:/bin/sh /mnt/onboard/.adds/kobicards/launch.sh`n"
    [System.IO.File]::WriteAllText($menuPath, $menu,
        [System.Text.UTF8Encoding]::new($false))
} catch {
    if (Test-Path -LiteralPath $target) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
    if (Test-Path -LiteralPath $backup) {
        Move-Item -LiteralPath $backup -Destination $target
    }
    throw
} finally {
    if (Test-Path -LiteralPath $incoming) {
        Remove-Item -LiteralPath $incoming -Recurse -Force
    }
}

Write-Host "Kobicards installed. Binary SHA-256: $sourceHash"
if (Test-Path -LiteralPath $backup) {
    Write-Host "Previous alpha preserved at $backup"
}
Write-Host "Safely eject, restart Kobo, then open Tweaks -> Kobicards."
