param(
    [switch]$DebugBuild
)

$ErrorActionPreference = "Stop"

$RootDir = Split-Path -Parent $PSScriptRoot
$UiDir   = $PSScriptRoot
$OutDir  = Join-Path $RootDir "build"
$ObjDir  = Join-Path $OutDir "obj_ui"

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
New-Item -ItemType Directory -Force -Path $ObjDir | Out-Null
$GenDir = Join-Path $OutDir "gen"
New-Item -ItemType Directory -Force -Path $GenDir | Out-Null

# Feedback direct-channel credentials (same rules as build.ps1).
$fbToken = $env:OCTANS_FB_TOKEN
$fbSecret = $env:OCTANS_FB_SECRET
$fbEnvFile = Join-Path $RootDir ".secrets\feedback.env"
if (Test-Path $fbEnvFile) {
    foreach ($line in (Get-Content $fbEnvFile -Encoding UTF8)) {
        if ($line -match '^\s*(?:OCTANS_FB_)?TOKEN\s*=\s*(.+?)\s*$') { if (-not $fbToken) { $fbToken = $matches[1] } }
        elseif ($line -match '^\s*(?:OCTANS_FB_)?SECRET\s*=\s*(.+?)\s*$') { if (-not $fbSecret) { $fbSecret = $matches[1] } }
    }
}
$fbHeader = Join-Path $GenDir "octans_fb_blob.h"
if ($fbToken -and $fbSecret) {
    $rawBytes = [System.Text.Encoding]::UTF8.GetBytes("$fbToken|$fbSecret")
    $fbKey = Get-Random -Minimum 1 -Maximum 255
    $obf = foreach ($b in $rawBytes) {
        $x = $b -bxor $fbKey
        (($x -shl 3) -bor ($x -shr 5)) -band 0xFF
    }
    $arr = ($obf | ForEach-Object { "0x{0:X2}" -f $_ }) -join ", "
    $keyStr = "0x{0:X2}" -f $fbKey
    $content = @"
#ifndef OCTANS_FB_BLOB_GENERATED
#define OCTANS_FB_BLOB_GENERATED 1
static const unsigned char kFbBlob[] = { $arr };
static const unsigned int kFbBlobLen = $($rawBytes.Length);
static const unsigned char kFbBlobKey = $keyStr;
#endif
"@
    Set-Content -Path $fbHeader -Value $content -Encoding ASCII
    Write-Host "[feedback] direct channel: ENABLED" -ForegroundColor Green
} else {
    $content = @"
#ifndef OCTANS_FB_BLOB_GENERATED
#define OCTANS_FB_BLOB_GENERATED 1
static const unsigned char kFbBlob[] = { 0 };
static const unsigned int kFbBlobLen = 0;
static const unsigned char kFbBlobKey = 0;
#endif
"@
    Set-Content -Path $fbHeader -Value $content -Encoding ASCII
    Write-Host "[feedback] direct channel: DISABLED" -ForegroundColor Yellow
}

# Locate LLVM-MinGW (UCRT) clang++ toolchain
$ClangExe = $null
$ArExe = $null
$ObjdumpExe = $null
$NmExe = $null

$WinGetRoots = @(
    (Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages\MartinStorsjo.LLVM-MinGW.UCRT*\llvm-mingw-*\bin"),
    "C:\llvm-mingw\bin",
    "D:\llvm-mingw\bin"
)

foreach ($pattern in $WinGetRoots) {
    $dirs = Get-ChildItem -Path $pattern -ErrorAction SilentlyContinue
    foreach ($d in $dirs) {
        $cand = Join-Path $d.FullName "clang++.exe"
        if (Test-Path $cand) {
            $ClangExe   = $cand
            $ArExe      = Join-Path $d.FullName "llvm-ar.exe"
            $ObjdumpExe = Join-Path $d.FullName "llvm-objdump.exe"
            $NmExe      = Join-Path $d.FullName "llvm-nm.exe"
            break
        }
    }
    if ($ClangExe) { break }
}

if (-not $ClangExe) {
    $cmd = Get-Command clang++ -ErrorAction SilentlyContinue
    if ($cmd) {
        $ClangExe = $cmd.Source
        $binDir = Split-Path -Parent $ClangExe
        $ArExe = Join-Path $binDir "llvm-ar.exe"
        $ObjdumpExe = Join-Path $binDir "llvm-objdump.exe"
        $NmExe = Join-Path $binDir "llvm-nm.exe"
    }
}

if (-not $ClangExe) {
    throw "Could not find LLVM-MinGW (UCRT) clang++.exe. Please install MartinStorsjo.LLVM-MinGW.UCRT."
}

Write-Host "[Octans UI] Toolchain: $ClangExe" -ForegroundColor Cyan

$CommonFlags = @(
    "-std=c++17",
    "-fno-exceptions",
    "-fno-rtti",
    "-fno-threadsafe-statics",
    "-Wall",
    "-Wextra",
    "-Wshadow",
    "-DUNICODE",
    "-D_UNICODE",
    "-DWIN32_LEAN_AND_MEAN",
    "-DNOMINMAX",
    "-I$RootDir\include",
    "-I$UiDir",
    "-I$GenDir"
)

if ($DebugBuild) {
    $CommonFlags += @("-O0", "-g")
} else {
    $CommonFlags += @("-Os", "-ffunction-sections", "-fdata-sections")
}

$LibSources = @(
    "ui_theme.cpp",
    "ui_fonts.cpp",
    "ui_i18n.cpp",
    "ui_brand.cpp",
    "ui_glyphs.cpp",
    "ui_tray.cpp",
    "ui_taskbar.cpp",
    "ui_rename_dlg.cpp",
    "ui_updater.cpp",
    "ui_about_dlg.cpp",
    "ui_feedback_dlg.cpp",
    "ui_diagnostics.cpp",
    "ui_agent_dlg.cpp",
    "ui_feedback_send.cpp",
    "ui_settings_dlg.cpp",
    "ui_menu.cpp",
    "ui_panel.cpp",
    "ui_api.cpp"
)

$LibObjs = @()
foreach ($src in $LibSources) {
    $srcPath = Join-Path $UiDir $src
    $objPath = Join-Path $ObjDir ($src -replace "\.cpp$", ".o")
    Write-Host "  [CC] ui/$src"
    & $ClangExe @CommonFlags -c $srcPath -o $objPath
    if ($LASTEXITCODE -ne 0) { throw "Compilation failed for $src" }
    $LibObjs += $objPath
}

# Build static library for seamless backend linkage
$LibOut = Join-Path $OutDir "liboctans_ui.a"
if (Test-Path $LibOut) { Remove-Item -Force $LibOut }
Write-Host "  [AR] build/liboctans_ui.a"
& $ArExe rcs $LibOut @LibObjs
if ($LASTEXITCODE -ne 0) { throw "Archive failed for liboctans_ui.a" }

# Compile standalone demo harness
$DemoObj = Join-Path $ObjDir "demo_main.o"
Write-Host "  [CC] ui/demo_main.cpp"
& $ClangExe @CommonFlags -c (Join-Path $UiDir "demo_main.cpp") -o $DemoObj
if ($LASTEXITCODE -ne 0) { throw "Compilation failed for demo_main.cpp" }

# Link standalone demo using pure Windows system libs (NO libstdc++ / NO network DLLs)
$DemoExe = Join-Path $OutDir "octans_ui_demo.exe"
$LinkFlags = @(
    "-mwindows",
    "-municode",
    "-nostdlib++",
    "-Wl,--gc-sections"
)
if (-not $DebugBuild) {
    $LinkFlags += "-Wl,-s"
}

$SysLibs = @(
    "-ld2d1",
    "-ldwrite",
    "-ldwmapi",
    "-lshell32",
    "-luser32",
    "-lgdi32",
    "-lole32",
    "-ladvapi32",
    "-lwinmm",
    "-lhid",
    "-luuid"
)

Write-Host "  [LD] build/octans_ui_demo.exe"
& $ClangExe @LinkFlags $DemoObj $LibOut @SysLibs -o $DemoExe
if ($LASTEXITCODE -ne 0) { throw "Link failed for octans_ui_demo.exe" }

# Stage lightweight private Anthropic Serif font beside executable for portable loading
$SrcFont = Join-Path $UiDir "fonts\AnthropicSerifWebText.ttf"
if (Test-Path $SrcFont) {
    $OutFontDir = Join-Path $OutDir "fonts"
    New-Item -ItemType Directory -Force -Path $OutFontDir | Out-Null
    Copy-Item -Force $SrcFont (Join-Path $OutFontDir "AnthropicSerifWebText.ttf")
}

if (-not (Test-Path $ObjdumpExe)) {
    throw "llvm-objdump.exe not found at $ObjdumpExe; cannot verify DLL imports!"
}
Write-Host "[Octans UI] DLL Imports:" -ForegroundColor Cyan
$imports = & $ObjdumpExe -p $DemoExe | Select-String "DLL Name:"
if ($LASTEXITCODE -ne 0) {
    throw "Failed to inspect PE imports for $DemoExe!"
}
$imports | ForEach-Object { Write-Host ("  " + $_.Line.Trim()) }
if ($imports -match "ws2_32|winhttp|wininet|d3d11|dxgi|dcomp|oleacc|libstdc\+\+|libgcc|tdh\.dll") {
    throw "Forbidden network, ETW, COM, or C++ runtime DLL imported by $DemoExe!"
}

Write-Host ""
Write-Host "[Octans UI] Build succeeded!" -ForegroundColor Green
Get-Item $LibOut, $DemoExe | Format-Table Name, @{Label="KB"; Expression={[math]::Round($_.Length / 1024, 1)}} -AutoSize

if (Test-Path $NmExe) {
    Write-Host "[Octans UI] Exported C ABI Symbols:" -ForegroundColor Cyan
    & $NmExe --defined-only $LibOut | Select-String "T octans_ui_"
}
