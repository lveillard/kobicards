param(
    [string]$Binary = "$PSScriptRoot\..\build-kobo\kobicards",
    [string]$SeedTool = "$PSScriptRoot\..\build\Release\kc_seed.exe"
)

$ErrorActionPreference = "Stop"
$repo = (Resolve-Path "$PSScriptRoot\..").Path
$stage = Join-Path $repo "dist\kobicards"
$app = Join-Path $stage ".adds\kobicards"
$database = Join-Path $app "data\kobicards.db"

if (-not (Test-Path -LiteralPath $Binary -PathType Leaf)) {
    throw "Missing Kobo binary: $Binary"
}
if (-not (Test-Path -LiteralPath $SeedTool -PathType Leaf)) {
    throw "Missing seed tool: $SeedTool"
}

if (Test-Path -LiteralPath $stage) {
    Remove-Item -LiteralPath $stage -Recurse -Force
}
New-Item -ItemType Directory -Path (Join-Path $app "data") -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $app "fonts") -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $app "logs") -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $repo "tools\install-kobo.ps1") `
    -Destination (Join-Path $stage "install-kobo.ps1")

Copy-Item -LiteralPath $Binary -Destination (Join-Path $app "kobicards")
Copy-Item -LiteralPath (Join-Path $repo "packaging\kobo\launch.sh") -Destination (Join-Path $app "launch.sh")
Copy-Item -LiteralPath (Join-Path $repo "app\assets\fonts\NotoSans-Regular.ttf") -Destination (Join-Path $app "fonts")
Copy-Item -LiteralPath (Join-Path $repo "app\assets\fonts\NotoSansCJKjp-Regular.otf") -Destination (Join-Path $app "fonts")

& $SeedTool $database `
    (Join-Path $repo "app\assets\data\japanese_starter.tsv") `
    (Join-Path $repo "app\assets\data\biology_cell_demo.tsv")
if ($LASTEXITCODE -ne 0) {
    throw "Seed generation failed with exit code $LASTEXITCODE"
}
foreach ($suffix in @("-journal", "-wal", "-shm")) {
    $sidecar = "$database$suffix"
    if (Test-Path -LiteralPath $sidecar) {
        Remove-Item -LiteralPath $sidecar -Force
    }
}

$archive = Join-Path $repo "dist\kobicards-kobo.zip"
if (Test-Path -LiteralPath $archive) {
    Remove-Item -LiteralPath $archive -Force
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::CreateFromDirectory($stage, $archive)
Write-Host "Package: $archive"
