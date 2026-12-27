<#
.SYNOPSIS
    Derlenmiş DLL'i çalışan oyuna yükler.
.EXAMPLE
    .\scripts\inject.ps1
.EXAMPLE
    .\scripts\inject.ps1 -Build -Wait
.EXAMPLE
    .\scripts\inject.ps1 -Dll nospread.dll -Process hlds.exe
#>
[CmdletBinding()]
param(
    [string] $Dll           = 'cs16.dll',
    [string] $Process       = 'hl.exe',
    [string] $Configuration = 'Release',
    [switch] $Build,
    [switch] $Wait
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$bin  = Join-Path $root "build\bin\$Configuration"

if ($Build) {
    Push-Location $root
    try {
        cmake --preset win32
        if ($LASTEXITCODE) { throw 'Yapılandırma başarısız.' }
        cmake --build build --config $Configuration
        if ($LASTEXITCODE) { throw 'Derleme başarısız.' }
    } finally { Pop-Location }
}

$dllPath  = Join-Path $bin $Dll
$injector = Join-Path $bin 'inject.exe'
foreach ($file in $dllPath, $injector) {
    if (-not (Test-Path -LiteralPath $file)) { throw "Bulunamadı: $file (önce -Build ile derleyin)" }
}

# Yüklü DLL yazmaya açılamaz. İkinci kopya kancaları zincirler ve oyunu bozar.
try { [IO.File]::Open($dllPath, 'Open', 'ReadWrite', 'None').Close() }
catch { throw "$Dll kullanımda. Oyunda F12 ile kaldırıp yeniden deneyin." }

$name = [IO.Path]::GetFileNameWithoutExtension($Process)
while (-not (Get-Process -Name $name -ErrorAction SilentlyContinue)) {
    if (-not $Wait) { throw "$Process çalışmıyor." }
    Write-Host "$Process bekleniyor..."
    Start-Sleep -Seconds 2
}

& $injector $dllPath $Process
exit $LASTEXITCODE
