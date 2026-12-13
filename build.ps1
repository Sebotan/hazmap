$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

function Import-VisualStudio {
    if ($env:VSCMD_ARG_TGT_ARCH) { return }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $root = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $root) { Write-Error "no Visual Studio with C++ tools found." }
    $variables = cmd /c "`"$(Join-Path $root 'Common7\Tools\VsDevCmd.bat')`" -arch=amd64 -host_arch=amd64 >nul 2>&1 && set"
    foreach ($line in $variables) {
        if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process') }
    }
}

function Link-App($exe, $resource, $skip) {
    $objects = Get-ChildItem out\obj\*.obj | Where-Object Name -ne $skip | ForEach-Object FullName
    & link.exe /nologo /SUBSYSTEM:WINDOWS /MANIFEST:EMBED "/MANIFESTUAC:level='asInvoker' uiAccess='false'" /MANIFESTINPUT:src\hazmap.manifest `
        "/OUT:$exe" "/MAP:$exe.map" $objects $resource `
        user32.lib gdi32.lib shell32.lib ole32.lib advapi32.lib winhttp.lib d2d1.lib dwrite.lib windowscodecs.lib crypt32.lib shcore.lib shlwapi.lib dxguid.lib uuid.lib imagehlp.lib wintrust.lib
    if ($LASTEXITCODE) { Write-Error "link failed" }
}

Import-VisualStudio
New-Item -ItemType Directory -Force out\obj | Out-Null
& rc.exe /nologo /fo out\obj\hazmap.res src\hazmap.rc
if ($LASTEXITCODE) { Write-Error "resource compile failed" }
& cl.exe /nologo /c /std:c++20 /EHsc /O2 /W4 /MT /utf-8 /MP /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Foout\obj\ src\*.cpp |
    Where-Object { $_ -notmatch '^\w+\.cpp$' }
if ($LASTEXITCODE) { Write-Error "compile failed" }
Link-App "out\hazmap-native-dev.exe" out\obj\hazmap.res installer.obj
Link-App "out\Hazmap.exe" out\obj\hazmap.res installer.obj
& rc.exe /nologo /fo out\obj\installer.res src\installer.rc
if ($LASTEXITCODE) { Write-Error "installer resource compile failed" }
Link-App "out\HazmapInstaller.exe" out\obj\installer.res main.obj
Write-Host "== built"
