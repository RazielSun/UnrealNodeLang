# NLX compile / evaluate benchmark: builds tools/nlx_bench.cpp with MSVC /O2 and runs it.
#   powershell -ExecutionPolicy Bypass -File Tools\nl_bench.ps1 [-Iterations 2000] [-Out <dir>]
param([int] $Iterations = 2000, [string] $Out = '')
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Lib = Join-Path $Root 'Source\ThirdParty\NodeLangLibrary'
if (-not $Out) {
	$Saved = if (Test-Path (Join-Path $Root '..\..\*.uproject')) { Join-Path $Root '..\..\Saved' } else { Join-Path $Root 'Saved' }
	$Out = Join-Path $Saved 'NodeLang\nl_bench'
}
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$Vs = & $VsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$VcVars = Join-Path $Vs 'VC\Auxiliary\Build\vcvars64.bat'
$env:PATH = "$(Split-Path $VsWhere);$env:PATH"
$Cmd = "cl /nologo /std:c++17 /O2 /W4 /WX /utf-8 /EHsc /I`"$Lib\include`" /Fo`"$Out\\`" /Fe`"$Out\nlx_bench.exe`" `"$Lib\tools\nlx_bench.cpp`" `"$Lib\src\nodelang.cpp`""
cmd /c "`"$VcVars`" >nul && $Cmd > `"$Out\build.log`" 2>&1"
if ($LASTEXITCODE -ne 0) { Get-Content "$Out\build.log" | Write-Host; exit 1 }
& "$Out\nlx_bench.exe" $Iterations
exit $LASTEXITCODE
