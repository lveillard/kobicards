param([string]$Repo = "$PSScriptRoot\..\..")

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path -LiteralPath $Repo).Path
$tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$testName = "kobicards-install-test-$([guid]::NewGuid().ToString('N'))"
$fakeKobo = Join-Path $tempRoot $testName
$package = Join-Path $repoRoot "dist\kobicards"
$installer = Join-Path $package "install-kobo.ps1"
$binary = Join-Path $repoRoot "build-kobo\kobicards"

New-Item -ItemType Directory -Path (Join-Path $fakeKobo ".kobo") -Force |
    Out-Null
$liveMenu = Join-Path $fakeKobo ".adds\nm"
New-Item -ItemType Directory -Path $liveMenu -Force | Out-Null
$strayBackup = Join-Path $liveMenu `
    "webui-preset.kobicards-dedupe-20260828.bak"
[IO.File]::WriteAllText($strayBackup,
    "menu_item:main:Kobicards:cmd_spawn:quiet:/duplicate`n")
try {
    & $installer -Kobo $fakeKobo
    $installed = Join-Path $fakeKobo ".adds\kobicards\kobicards"
    if ((Get-FileHash -LiteralPath $installed).Hash -ne
        (Get-FileHash -LiteralPath $binary).Hash) {
        throw "Installed binary hash mismatch."
    }

    [IO.File]::WriteAllText(
        (Join-Path $fakeKobo ".adds\kobicards\old-marker"), "old")
    & $installer -Kobo $fakeKobo

    $backups = @(Get-ChildItem -LiteralPath (Join-Path $fakeKobo ".adds") `
        -Directory -Filter ".kobicards-backup-*")
    if ($backups.Count -ne 1 -or
        -not (Test-Path -LiteralPath (Join-Path $backups[0].FullName "old-marker"))) {
        throw "The previous installation was not preserved."
    }
    $menu = [IO.File]::ReadAllText((Join-Path $fakeKobo ".adds\nm\kobicards"))
    if (-not $menu.StartsWith("menu_item:main:Kobicards:")) {
        throw "NickelMenu entry missing."
    }
    if (Test-Path -LiteralPath $strayBackup) {
        throw "A Kobicards menu backup remains in NickelMenu's live directory."
    }
    $movedMenuBackup = Join-Path $fakeKobo `
        ".adds\kobicards-menu-backups\webui-preset.kobicards-dedupe-20260828.bak"
    if (-not (Test-Path -LiteralPath $movedMenuBackup)) {
        throw "The Kobicards menu backup was not preserved outside NickelMenu."
    }
    Write-Host "PASS package + atomic installer + backup + NickelMenu cleanup"
} finally {
    $resolved = [IO.Path]::GetFullPath($fakeKobo)
    if (-not $resolved.StartsWith($tempRoot,
            [StringComparison]::OrdinalIgnoreCase) -or
        -not (Split-Path $resolved -Leaf).StartsWith(
            "kobicards-install-test-")) {
        throw "Refusing unsafe test cleanup: $resolved"
    }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
