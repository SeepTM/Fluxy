param([string]$Toolchain="")
$ErrorActionPreference="Stop"
$repo=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$preview=Join-Path $repo 'design-preview'
if(!$Toolchain){$Toolchain=Join-Path (Split-Path $repo -Parent) 'Toolchain\msys64\ucrt64'}
$u=(Resolve-Path $Toolchain).Path
$oldPath=$env:PATH
$oldPlatform=$env:QT_QPA_PLATFORM
$oldPluginPath=$env:QT_PLUGIN_PATH
try {
    $env:PATH="$u\bin;$env:PATH"
    $env:QT_QPA_PLATFORM='offscreen'
    $env:QT_PLUGIN_PATH="$u\share\qt6\plugins"
    $uic=@("$u\bin\uic.exe","$u\share\qt6\bin\uic.exe") | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if(!$uic){throw 'Qt uic.exe not found in toolchain'}
    & $uic "$repo\src\nekobox\ui\mainwindow.ui" -o "$preview\ui_mainwindow.h"
    if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
    $cpp=Join-Path $PSScriptRoot 'studio_layout_qa.cpp'
    $exe=Join-Path $PSScriptRoot 'studio_layout_qa.exe'
    & "$u\bin\g++.exe" -std=c++20 -O0 -I"$preview\stubs" -I"$preview" -I"$repo\src" -I"$u\include\qt6" -I"$u\include\qt6\QtCore" -I"$u\include\qt6\QtWidgets" -I"$u\include\qt6\QtGui" $cpp -L"$u\lib" -lQt6Widgets -lQt6Gui -lQt6Core -o $exe
    if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
    & $exe "$repo\res\qss\Studio.qss" 2>&1 | Tee-Object -FilePath (Join-Path $PSScriptRoot 'studio_layout_qa.log')
    exit $LASTEXITCODE
} finally {
    $env:PATH=$oldPath
    $env:QT_QPA_PLATFORM=$oldPlatform
    $env:QT_PLUGIN_PATH=$oldPluginPath
}
