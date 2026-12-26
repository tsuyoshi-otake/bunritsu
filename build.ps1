[CmdletBinding()]
param(
    [string]$CoreDirectory = (Join-Path $PSScriptRoot '..\bunritsu-core'),
    [string]$BuildDirectory = (Join-Path $PSScriptRoot 'build'),
    [string]$OtakDirectory = (Join-Path $PSScriptRoot '..\otak-lsp'),
    [string]$RuntimeDirectory
)
$ErrorActionPreference = 'Stop'
if (!(Test-Path -LiteralPath (Join-Path $CoreDirectory 'include\bunritsu.h'))) {
    throw '文律 Core のディレクトリを -CoreDirectory で指定してください。'
}
$cmake = Get-Command cmake.exe -CommandType Application -ErrorAction SilentlyContinue |
    Select-Object -First 1 -ExpandProperty Source
if (!$cmake) {
    $locator = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $locator) {
        $cmake = & $locator -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.CMake.Project -find 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' |
            Select-Object -First 1
    }
}
if (!$cmake) { throw 'Visual Studio 2022 の CMake ツールを確認してください。' }
$ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
& $cmake -S $PSScriptRoot -B $BuildDirectory -G 'Visual Studio 17 2022' -A x64 "-DBUNRITSU_CORE_DIR=$CoreDirectory"
if ($LASTEXITCODE) { throw 'CMake の構成に失敗しました。' }
& $cmake --build $BuildDirectory --config Release --parallel 3
if ($LASTEXITCODE) { throw 'ビルドに失敗しました。' }
$assets = Join-Path $BuildDirectory 'assets'
$pack = @((Join-Path $CoreDirectory 'scripts\pack-assets.cjs'), $OtakDirectory, $assets)
if ($RuntimeDirectory) { $pack += $RuntimeDirectory }
& node @pack
if ($LASTEXITCODE) { throw '辞書とモデルの準備に失敗しました。' }
& $ctest --test-dir $BuildDirectory -C Release --output-on-failure
if ($LASTEXITCODE) { throw 'テストに失敗しました。' }
$output = Join-Path $PSScriptRoot 'out'
[void][IO.Directory]::CreateDirectory($output)
Copy-Item -LiteralPath $assets -Destination $output -Recurse -Force
Copy-Item -LiteralPath (Join-Path $BuildDirectory 'Release\bunritsu.exe') -Destination $output
Write-Output (Join-Path $output 'bunritsu.exe')
