<#
Cuts a release and installs it in the local OBS Studio, in one go, so the
published version and the one actually running can never drift apart.

  .\release.ps1 -Version 2.1.0      bump, build, test, tag, push, install
  .\release.ps1 -InstallOnly        build, test and install the current tree

The tag push is what publishes: CI builds the installer from the tag and
attaches it to a GitHub release. The local install runs that same installer
script, which removes the previous plugin files before copying the new ones.
#>
param(
    [string]$Version,
    [switch]$InstallOnly,
    # Only for an OBS that lives in a folder you can write to (portable install).
    [string]$ObsDir
)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

function Invoke-Tool {
    $exe, $rest = $args
    & $exe @rest
    if ($LASTEXITCODE -ne 0) { throw "$exe failed (exit code $LASTEXITCODE)" }
}

function Find-Tool([string]$name, [string[]]$fallbacks) {
    $cmd = Get-Command $name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $hit = $fallbacks | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
    if (-not $hit) { throw "$name not found: install it or put it on PATH" }
    $hit
}

# ---- Preflight: fail before anything is changed or published ----
if (-not $InstallOnly) {
    if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw 'Give -Version as MAJOR.MINOR.PATCH, for example 2.1.0' }
    if (git status --porcelain) { throw 'The working tree has uncommitted changes: commit or stash them first' }
    if (git tag --list "v$Version") { throw "Tag v$Version already exists" }
}
# The plugin DLL is locked while OBS runs, and closing OBS for the user could
# cut a live stream. Refuse up front instead.
if (Get-Process obs64 -ErrorAction SilentlyContinue) { throw 'OBS Studio is running: close it, then run this again' }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
# Visual Studio ships its own CMake, which is rarely on PATH.
$vsCmake = if (Test-Path $vswhere) {
    Join-Path (& $vswhere -latest -property installationPath) 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
}
$cmake = Find-Tool 'cmake' @($vsCmake)
$ctest = Join-Path (Split-Path $cmake) 'ctest.exe'
$iscc = Find-Tool 'ISCC' @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe")

# ---- Version: buildspec.json feeds the DLL and CI, installer.iss the installer ----
if (-not $InstallOnly) {
    $utf8 = [Text.UTF8Encoding]::new($false)
    $spec = [IO.File]::ReadAllText("$PSScriptRoot\buildspec.json")
    $spec = [regex]::Replace($spec, '("displayName":\s*"[^"]*",\s*"version":\s*")[^"]+', "`${1}$Version")
    [IO.File]::WriteAllText("$PSScriptRoot\buildspec.json", $spec, $utf8)
    $iss = [IO.File]::ReadAllText("$PSScriptRoot\installer.iss")
    $iss = [regex]::Replace($iss, '(#define AppVersion ")[^"]+', "`${1}$Version")
    [IO.File]::WriteAllText("$PSScriptRoot\installer.iss", $iss, $utf8)
}

# ---- Build, test, package ----
Invoke-Tool $cmake --preset windows-x64 -DENABLE_TESTS=ON
git checkout -- cmake/.CMakeBuildNumber   # every configure bumps this tracked counter
Invoke-Tool $cmake --build build_x64 --config Release --parallel
Invoke-Tool $ctest --test-dir build_x64 -C Release --output-on-failure
Invoke-Tool $iscc /Q installer.iss
$setup = Join-Path $PSScriptRoot 'installer_output\TwitchTranscodeChecker_Setup.exe'
$dll = Join-Path $PSScriptRoot 'build_x64\Release\obs-transcode-checker.dll'

# ---- Publish ----
if (-not $InstallOnly) {
    # Nothing to commit when the files already carry this version.
    if (git status --porcelain buildspec.json installer.iss) {
        Invoke-Tool git commit -m "release: v$Version" -- buildspec.json installer.iss
    }
    Invoke-Tool git tag "v$Version"
    Invoke-Tool git push origin HEAD "v$Version"
}

# ---- Install in the local OBS ----
$log = Join-Path $env:TEMP 'TwitchTranscodeChecker_install.log'
$setupArgs = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=`"$log`"")
if ($ObsDir) {
    $setupArgs += '/CURRENTUSER', "/DIR=`"$ObsDir`""
    $p = Start-Process $setup -ArgumentList $setupArgs -Wait -PassThru
} else {
    # Program Files needs admin rights: Windows asks for them here.
    $p = Start-Process $setup -ArgumentList $setupArgs -Wait -PassThru -Verb RunAs
}
if ($p.ExitCode -ne 0) { throw "The installer failed (exit code $($p.ExitCode)), see $log" }

$target = (Select-String -Path $log -Pattern 'Dest filename: (.+\\obs-transcode-checker\.dll)' | Select-Object -Last 1).Matches.Groups[1].Value
if (-not $target -or (Get-FileHash $target).Hash -ne (Get-FileHash $dll).Hash) {
    throw "The plugin in OBS does not match the build that was just made, see $log"
}
"Installed and verified: $target"
