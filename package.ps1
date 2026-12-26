[CmdletBinding()]
param(
    [string]$CoreDirectory = (Join-Path $PSScriptRoot '..\bunritsu-core'),
    [string]$BuildDirectory = (Join-Path $PSScriptRoot 'build'),
    [string]$Iscc = (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'),
    [string]$CrtDirectory
)
$ErrorActionPreference = 'Stop'
$CoreDirectory = (Resolve-Path -LiteralPath $CoreDirectory).Path
$BuildDirectory = [IO.Path]::GetFullPath($BuildDirectory)
# Rust の panic に埋め込まれるビルド元のユーザー名と絶対パスを配布物に残さない。
$previous = $env:CARGO_ENCODED_RUSTFLAGS
[string[]]$flags = @(if ($previous) { $previous } else { $env:RUSTFLAGS -split '\s+' | Where-Object { $_ } })
foreach ($path in @($HOME, $CoreDirectory, $BuildDirectory, $PSScriptRoot, $env:CARGO_HOME)) {
    if ($path) { $flags += "--remap-path-prefix=$path=/build" }
}
try {
    $env:CARGO_ENCODED_RUSTFLAGS = $flags -join [char]31
    & (Join-Path $PSScriptRoot 'build.ps1') -BuildDirectory $BuildDirectory -CoreDirectory $CoreDirectory
} finally {
    $env:CARGO_ENCODED_RUSTFLAGS = $previous
}

if (!$CrtDirectory) {
    $locator = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $CrtDirectory = & $locator -latest -products '*' -version '[17.0,18.0)' -find 'VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT\*' |
        Sort-Object -Descending | Select-Object -First 1
}
if (!$CrtDirectory -or !(Test-Path -LiteralPath $Iscc)) { throw 'Visual C++ 再頒布ファイルと Inno Setup 6 が必要です。' }
$CrtDirectory = (Resolve-Path -LiteralPath $CrtDirectory).Path
$bundle = Join-Path $BuildDirectory 'bundle'
[void][IO.Directory]::CreateDirectory($bundle)
$exe = Join-Path $PSScriptRoot 'out\bunritsu.exe'
$version = (Get-Item -LiteralPath $exe).VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw '製品バージョンが不正です。' }
& node (Join-Path $PSScriptRoot 'installer\notices.cjs') $CoreDirectory $bundle $exe
if ($LASTEXITCODE) { throw 'ライセンスまたは個人パスの確認に失敗しました。' }
& $Iscc /Qp "/O$bundle" "/DProductVersion=$version" "/DDistribution=$bundle" "/DCrt=$CrtDirectory" (Join-Path $PSScriptRoot 'installer\bunritsu.iss')
if ($LASTEXITCODE) { throw 'インストーラーの作成に失敗しました。' }
$file = Join-Path $bundle "bunritsu-$version-setup-x64.exe"
$hash = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllText("$file.sha256", "$hash  $([IO.Path]::GetFileName($file))" + [Environment]::NewLine)
Write-Output $file
