# Windows twin of nl_lib_test.sh: builds the nodelang library standalone with MSVC (and clang-cl when installed) at /W4 /WX,
# runs its tests and checks every corpus golden, the formatter goldens and the check --json goldens.
# Each compiler also builds a /fp:fast variant (clang-cl maps it to -ffast-math) that must give the same results,
# and the CLI is checked on a BOM file and in a folder with non-ASCII characters.
# Exit: 0 ok, 1 failure, 2 no compiler. Output under $env:NODELANG_SAVED else Saved\NodeLang\nl_lib_test of the project that holds the plugin, or of the plugin.
#   powershell -ExecutionPolicy Bypass -File Tools\nl_lib_test.ps1
param([string] $Out = '')
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Lib = Join-Path $Root 'Source\ThirdParty\NodeLangLibrary'
if (-not $Out) { $Out = if ($env:NODELANG_SAVED) { $env:NODELANG_SAVED } else {
	$Saved = if (Test-Path (Join-Path $Root '..\..\*.uproject')) { Join-Path $Root '..\..\Saved' } else { Join-Path $Root 'Saved' }
	Join-Path $Saved 'NodeLang\nl_lib_test' } }
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path

$VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $VsWhere)) { Write-Error 'nl_lib_test: vswhere not found (Visual Studio with C++ tools required)'; exit 2 }
$Vs = & $VsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $Vs) { Write-Error 'nl_lib_test: no Visual Studio with the C++ x64 toolset'; exit 2 }
$VcVars = Join-Path $Vs 'VC\Auxiliary\Build\vcvars64.bat'
$env:PATH = "$(Split-Path $VsWhere);$env:PATH"   # vcvars calls vswhere by name

$Status = 0
function Fail([string] $Message) { Write-Host "FAIL $Message" -ForegroundColor Red; $script:Status = 1 }

function Build([string] $Name, [string] $Compiler, [string] $ExtraFlags = '') {
	$Dir = Join-Path $Out $Name
	New-Item -ItemType Directory -Force $Dir | Out-Null
	$Flags = "/nologo /std:c++17 /O2 /W4 /WX /utf-8 /EHsc $ExtraFlags /I`"$Lib\include`""
	$Cmds = @(
		"$Compiler $Flags /Fo`"$Dir\\`" /Fe`"$Dir\nodelang_tests.exe`" `"$Lib\tests\run_tests.cpp`" `"$Lib\src\nodelang.cpp`"",
		"$Compiler $Flags /Fo`"$Dir\\`" /Fe`"$Dir\nodelang_cli.exe`" `"$Lib\tools\nodelang_cli.cpp`" `"$Lib\src\nodelang.cpp`""
	)
	foreach ($C in $Cmds) {
		cmd /c "`"$VcVars`" >nul && $C > `"$Dir\build.log`" 2>&1"
		if ($LASTEXITCODE -ne 0) { Get-Content "$Dir\build.log" | Write-Host; Fail "$Name build"; return $null }
	}
	return $Dir
}

function Check([string] $Name, [string] $Dir) {
	Write-Host "== $Name =="
	& "$Dir\nodelang_tests.exe" "$Lib\spec\corpus"
	if ($LASTEXITCODE -ne 0) { Fail "$Name nodelang_tests"; return }
	$Fmt = Join-Path $Dir 'fmt'
	Remove-Item -Recurse -Force $Fmt -ErrorAction SilentlyContinue; New-Item -ItemType Directory $Fmt | Out-Null
	foreach ($Ng in Get-ChildItem "$Lib\spec\corpus\*.ng") {
		$Copy = Join-Path $Fmt $Ng.Name; Copy-Item $Ng.FullName $Copy
		& "$Dir\nodelang_cli.exe" fmt $Copy | Out-Null
		& "$Dir\nodelang_cli.exe" fmt --check $Copy | Out-Null
		if ($LASTEXITCODE -ne 0) { Fail "formatter not idempotent: $($Ng.Name)" }
	}
	foreach ($Ng in Get-ChildItem "$Lib\spec\fmt\*.in.ng") {
		$Expected = $Ng.FullName -replace '\.in\.ng$', '.expected.ng'
		$Copy = Join-Path $Fmt ($Ng.Name -replace '\.in\.ng$', '.ng'); Copy-Item $Ng.FullName $Copy
		& "$Dir\nodelang_cli.exe" fmt $Copy | Out-Null
		if ([IO.File]::ReadAllText($Expected) -ne [IO.File]::ReadAllText($Copy)) { Fail "fmt golden differs: $($Ng.Name)" }
	}
	foreach ($Ng in Get-ChildItem "$Lib\spec\check_json\*.ng") {
		$Golden = $Ng.FullName -replace '\.ng$', '.json'
		$Actual = (& "$Dir\nodelang_cli.exe" check --json $Ng.FullName 2>$null) -join "`n"
		if ($LASTEXITCODE -ne 1) { Fail "check --json did not report errors: $($Ng.Name)"; continue }
		$Actual = $Actual.Replace($Ng.FullName.Replace('\', '\\'), '<file>').Replace($Ng.FullName, '<file>')
		if ($Actual.TrimEnd() -ne ([IO.File]::ReadAllText($Golden)).TrimEnd()) { Fail "check --json golden differs: $($Ng.Name)" }
	}
	$N = 0
	foreach ($Ng in Get-ChildItem "$Lib\spec\corpus\*.ng") {
		$Golden = $Ng.FullName -replace '\.ng$', '.json'
		$Actual = Join-Path $Dir 'actual.json'
		cmd /c "`"$Dir\nodelang_cli.exe`" `"$($Ng.FullName)`" --messages > `"$Actual`" 2>nul"
		# stdout is in text mode on Windows: the CLI's "\n" arrives as CRLF
		if ([IO.File]::ReadAllText($Golden) -ne [IO.File]::ReadAllText($Actual).Replace("`r`n", "`n")) { Fail "golden differs: $($Ng.Name)" }
		$N++
	}
	CliChecks $Name $Dir
	Write-Host "${Name}: $N goldens compared; fmt, check-json, BOM and non-ASCII paths checked"
}

# A UTF-8 BOM before the header is not text, and paths with characters outside the ANSI code page open.
function CliChecks([string] $Name, [string] $Dir) {
	$Cli = Join-Path $Dir 'nodelang_cli.exe'
	$Utf8 = New-Object Text.UTF8Encoding($false)
	$Work = Join-Path $Dir 'cli'
	Remove-Item -Recurse -Force $Work -ErrorAction SilentlyContinue; New-Item -ItemType Directory $Work | Out-Null
	$Bom = [byte[]](0xEF, 0xBB, 0xBF)

	$BomNg = Join-Path $Work 'bom.ng'
	[IO.File]::WriteAllBytes($BomNg, [byte[]]($Bom + $Utf8.GetBytes("#! nodelang 0.4 test`nx = T()`n")))
	$Diags = & $Cli check --json $BomNg
	if ($LASTEXITCODE -ne 0 -or $Diags) { Fail "$Name check --json on a BOM file: exit $LASTEXITCODE $Diags" }
	$Dump = (& $Cli $BomNg --messages) -join "`n"
	if ($LASTEXITCODE -ne 0 -or $Dump -notmatch '"header":\{"major":0,"minor":4,"dialect":"test"\}' -or $Dump -notmatch '"diags":\[\]') { Fail "$Name dump of a BOM file: $Dump" }
	$BomFmt = Join-Path $Work 'bom_fmt.ng'
	[IO.File]::WriteAllBytes($BomFmt, [byte[]]($Bom + $Utf8.GetBytes("#! nodelang 0.4 test`nx=T()`n")))
	& $Cli fmt $BomFmt | Out-Null
	$Want = [byte[]]($Bom + $Utf8.GetBytes("#! nodelang 0.4 test`nx = T()`n"))
	if ([Convert]::ToBase64String([IO.File]::ReadAllBytes($BomFmt)) -ne [Convert]::ToBase64String($Want)) { Fail "$Name fmt does not keep the BOM" }

	# A folder and a file name outside cp1251 and cp1252: Cyrillic + Katakana ("proverka_tesuto"), built from code points so
	# this script stays ASCII for Windows PowerShell 5.1.
	$Folder = -join [char[]](0x043F, 0x0440, 0x043E, 0x0432, 0x0435, 0x0440, 0x043A, 0x0430, 0x5F, 0x30C6, 0x30B9, 0x30C8)
	$File = (-join [char[]](0x0444, 0x0430, 0x0439, 0x043B)) + '.ng'
	$UniDir = Join-Path $Work $Folder
	New-Item -ItemType Directory -Force $UniDir | Out-Null
	$Corpus = Get-ChildItem "$Lib\spec\corpus\*.ng" | Where-Object { $_.Name -notmatch '^err_|_future\.ng$' } | Select-Object -First 1
	$UniNg = Join-Path $UniDir $File
	Copy-Item -LiteralPath $Corpus.FullName -Destination $UniNg
	$Actual = Join-Path $Work 'uni.json'
	cmd /c "`"$Cli`" `"$UniNg`" --messages > `"$Actual`" 2>nul"
	$Golden = [IO.File]::ReadAllText(($Corpus.FullName -replace '\.ng$', '.json'))
	if ($LASTEXITCODE -ne 0 -or $Golden -ne [IO.File]::ReadAllText($Actual).Replace("`r`n", "`n")) { Fail "$Name dump of a file in a non-ASCII folder (exit $LASTEXITCODE)" }
	& $Cli fmt $UniNg | Out-Null
	if ($LASTEXITCODE -ne 0) { Fail "$Name fmt in a non-ASCII folder (exit $LASTEXITCODE)" }
	& $Cli fmt --check $UniNg | Out-Null
	if ($LASTEXITCODE -ne 0) { Fail "$Name fmt --check in a non-ASCII folder (exit $LASTEXITCODE)" }
	$BadNg = Join-Path $UniDir ('bad_' + $File)
	Copy-Item -LiteralPath "$Lib\spec\check_json\unexpected.ng" -Destination $BadNg
	$CheckOut = Join-Path $Work 'uni_check.json'
	cmd /c "`"$Cli`" check --json `"$BadNg`" > `"$CheckOut`" 2>nul"
	$Text = [IO.File]::ReadAllText($CheckOut, $Utf8)
	if ($LASTEXITCODE -ne 1 -or -not $Text.Contains('"code":"NL0003"') -or -not $Text.Contains('"file":"' + $BadNg.Replace('\', '\\') + '"')) {
		Fail "$Name check --json in a non-ASCII folder (exit $LASTEXITCODE): $Text"
	}
}

$Msvc = Build 'msvc' 'cl'
if ($Msvc) { Check 'msvc' $Msvc }
# Unreal Game targets compile with /fp:fast; the library must give the same results (NLX corpus, goldens, div by zero).
$MsvcFast = Build 'msvc-fpfast' 'cl' '/fp:fast'
if ($MsvcFast) { Check 'msvc-fpfast' $MsvcFast }
# The number fallback that libc++ platforms (Android, Apple, older Linux) compile instead of std::from_chars /
# to_chars, forced on MSVC: every golden, the locale check and the from_chars parity table must still pass.
$MsvcFallback = Build 'msvc-number-fallback' 'cl' '/DNODELANG_FORCE_NUMBER_FALLBACK'
if ($MsvcFallback) { Check 'msvc-number-fallback' $MsvcFallback }

# Opcode and text fuzz under AddressSanitizer: a corrupt program must fail with a status, never read outside its arrays.
$Asan = Join-Path $Out 'msvc-asan'
New-Item -ItemType Directory -Force $Asan | Out-Null
$AsanCmd = "cl /nologo /std:c++17 /O1 /Zi /W4 /WX /utf-8 /EHsc /fsanitize=address /I`"$Lib\include`" /Fo`"$Asan\\`" /Fd`"$Asan\\`" /Fe`"$Asan\nodelang_tests.exe`" `"$Lib\tests\run_tests.cpp`" `"$Lib\src\nodelang.cpp`""
cmd /c "`"$VcVars`" >nul && $AsanCmd > `"$Asan\build.log`" 2>&1"
if ($LASTEXITCODE -ne 0) { Get-Content "$Asan\build.log" | Write-Host; Fail 'msvc-asan build' }
else {
	Write-Host '== msvc-asan =='
	# the ASan runtime DLL sits next to cl.exe: run inside the vcvars environment
	cmd /c "`"$VcVars`" >nul && `"$Asan\nodelang_tests.exe`" `"$Lib\spec\corpus`" > `"$Asan\run.log`" 2>&1"
	$AsanExit = $LASTEXITCODE
	Get-Content "$Asan\run.log" | Select-Object -Last 6 | Write-Host
	if ($AsanExit -ne 0) { Fail "msvc-asan nodelang_tests (exit $AsanExit, see $Asan\run.log)" }
}

# The Unreal modules compile the compiler (nodelang.cpp with NODELANG_SPLIT_RUNTIME) and the runtime (nlx_runtime.cpp)
# as separate translation units. Link them together once more: nothing missing, nothing defined twice.
$Split = Join-Path $Out 'msvc-split'
New-Item -ItemType Directory -Force $Split | Out-Null
$SplitCmd = "cl /nologo /std:c++17 /O2 /W4 /WX /utf-8 /EHsc /I`"$Lib\include`" /DNODELANG_SPLIT_RUNTIME /Fo`"$Split\\`" /Fe`"$Split\nodelang_tests.exe`" `"$Lib\tests\run_tests.cpp`" `"$Lib\src\nodelang.cpp`" `"$Lib\src\nlx_runtime.cpp`""
cmd /c "`"$VcVars`" >nul && $SplitCmd > `"$Split\build.log`" 2>&1"
if ($LASTEXITCODE -ne 0) { Get-Content "$Split\build.log" | Write-Host; Fail 'msvc-split build' }
else {
	Write-Host '== msvc-split =='
	& "$Split\nodelang_tests.exe" "$Lib\spec\corpus"
	if ($LASTEXITCODE -ne 0) { Fail 'msvc-split nodelang_tests' }
}
$ClangCl = Join-Path $Vs 'VC\Tools\Llvm\x64\bin\clang-cl.exe'
# a standalone LLVM install works too (it uses the MSVC STL as well: libc++ is not part of the Windows LLVM packages)
if (-not (Test-Path $ClangCl) -and (Test-Path "$env:ProgramFiles\LLVM\bin\clang-cl.exe")) { $ClangCl = "$env:ProgramFiles\LLVM\bin\clang-cl.exe" }
if (Test-Path $ClangCl) {
	$Clang = Build 'clang-cl' "`"$ClangCl`""
	if ($Clang) { Check 'clang-cl' $Clang }
	$ClangFast = Build 'clang-cl-ffast-math' "`"$ClangCl`"" '/fp:fast'
	if ($ClangFast) { Check 'clang-cl-ffast-math' $ClangFast }
} else { Write-Host 'clang-cl not installed: MSVC only' }
if ($Status -eq 0) { Write-Host 'nl_lib_test: OK' }
exit $Status
