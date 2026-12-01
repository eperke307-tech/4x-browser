param(
    [switch]$UpdateAdblock,
    [string]$OutName = "4xBrowser.exe"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$w64 = "C:\Users\eperk\.gemini\antigravity\scratch\custom-os\tools\w64devkit\bin"

if (Test-Path "$w64\gcc.exe") {
    $gcc = "$w64\gcc.exe"
    $windres = "$w64\windres.exe"
} else {
    $gccCmd = Get-Command gcc -ErrorAction SilentlyContinue
    $wrCmd = Get-Command windres -ErrorAction SilentlyContinue
    if (-not $gccCmd -or -not $wrCmd) { throw "gcc and windres must be on PATH" }
    $gcc = $gccCmd.Source
    $windres = $wrCmd.Source
}

$py = "C:\Users\eperk\AppData\Local\Python\bin\python.exe"
if (-not (Test-Path $py)) {
    $pyCmd = Get-Command python -ErrorAction SilentlyContinue
    if (-not $pyCmd) { $pyCmd = Get-Command python3 -ErrorAction SilentlyContinue }
    if ($pyCmd) { $py = $pyCmd.Source } else { $py = $null }
}

# Fetch WebView2.h from official Microsoft.Web.WebView2 NuGet if missing (e.g. fresh clone / CI)
$wv2Dir = "$root\tools\wv2"
if (-not (Test-Path "$wv2Dir\WebView2.h")) {
    Write-Host "Fetching Microsoft.Web.WebView2 header..."
    New-Item -ItemType Directory -Force -Path $wv2Dir | Out-Null
    $nupkg = "$wv2Dir\wv2.zip"
    Invoke-WebRequest -Uri "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2" -OutFile $nupkg
    $tmp = "$wv2Dir\_extract"
    Expand-Archive -Path $nupkg -DestinationPath $tmp -Force
    Copy-Item "$tmp\build\native\include\WebView2.h" "$wv2Dir\WebView2.h" -Force
    Remove-Item $nupkg, $tmp -Recurse -Force
}

if ($UpdateAdblock -or -not (Test-Path "$root\src\adblock_data.h")) {
    if (-not $py) { throw "Python is required to generate adblock_data.h" }
    & $py "$root\tools\gen_adblock.py"
}

if (-not (Test-Path "$root\assets\4x_logo.ico")) {
    if (-not $py) { throw "Python is required to generate 4x_logo.ico" }
    & $py "$root\tools\gen_icon.py"
}

$objDir = "$root\build_obj"
New-Item -ItemType Directory -Force -Path $objDir | Out-Null

& $windres "$root\src\resource.rc" -O coff -o "$objDir\resource.o"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$cflags = @("-Os", "-fstack-protector-strong", "-fno-ident", "-fno-asynchronous-unwind-tables", "-fmerge-all-constants", "-Wall", "-Wextra", "-Werror", "-D__USE_MINGW_ANSI_STDIO=0", "-ffunction-sections")
& $gcc @cflags -c "$root\src\main.c"    -o "$objDir\main.o"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $gcc @cflags -c "$root\src\tab.c"     -o "$objDir\tab.o"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $gcc @cflags -c "$root\src\adblock.c" -o "$objDir\adblock.o"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $gcc @cflags -c "$root\src\html.c"    -o "$objDir\html.o"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $gcc @cflags -c "$root\src\net.c"     -o "$objDir\net.o"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $gcc @cflags -c "$root\src\vault.c"   -o "$objDir\vault.o"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $gcc -Os -fstack-protector-strong -fno-ident -fno-asynchronous-unwind-tables -fmerge-all-constants -Wall -Wextra -Wno-attributes -D__USE_MINGW_ANSI_STDIO=0 -ffunction-sections -isystem "$wv2Dir" -c "$root\src\wv2.c" -o "$objDir\wv2.o"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$out = "$root\$OutName"
& $gcc -s -mwindows "-Wl,--gc-sections,--dynamicbase,--high-entropy-va,--nxcompat" `
    "$objDir\main.o" "$objDir\tab.o" "$objDir\adblock.o" "$objDir\html.o" "$objDir\net.o" "$objDir\vault.o" "$objDir\wv2.o" "$objDir\resource.o" `
    -o $out -lwinhttp -lbcrypt -luser32 -lgdi32 -lkernel32 -lole32 -ladvapi32 -luuid

if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Remove-Item $objDir -Recurse -Force -ErrorAction SilentlyContinue

$sz = (Get-Item $out).Length
Write-Host ("Built {0}: {1} bytes ({2:N2} KB)" -f $OutName, $sz, ($sz / 1024.0))
