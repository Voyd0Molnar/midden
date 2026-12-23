# SPDX-License-Identifier: MPL-2.0
# Packs the folder build-windows.cmd installed (%LOCALAPPDATA%\midden-ci-dist)
# into an MSIX for the Microsoft Store:
#  1. copies it into a layout folder without the VC runtime DLLs (the Store's
#     Microsoft.VCLibs framework brings them), with Assets\ made by
#     midden-msix-assets from resources\icons\midden.svg;
#  2. fills packaging\windows\AppxManifest.xml.in;
#  3. MakePri, then MakeAppx pack, from the newest Windows SDK;
#  4. signs it only for a local test, with -TestSign: a self-made certificate
#     for $Publisher in the current user's own store (Cert:\CurrentUser\My,
#     made once). Trusting it on a machine is the user's step: the script
#     prints the command. The Store signs the real package itself.
# Prints "MSIX <file>" or stops at the first error.
#
#   powershell -ExecutionPolicy Bypass -File tools\windows\msix-windows.ps1 -TestSign
#
# The identity is the Store's (Partner Center, Product identity). Without
# -TestSign the package is unsigned: that is what goes to Partner Center, which
# signs it itself. -TestSign signs it with a self-made certificate whose
# subject is the same Publisher, for installing it on a test machine.
param(
    [string]$Stage = "$env:LOCALAPPDATA\midden-ci-dist",
    [string]$Build = "$env:LOCALAPPDATA\midden-ci",
    [string]$Out = "$env:LOCALAPPDATA\midden-msix",
    [string]$Source = "$PSScriptRoot\..\..",
    [string]$QtDir = 'C:\Qt\6.8.3\msvc2022_64',
    # The identity Partner Center gave the reserved name MIDDEN (Product identity page).
    [string]$Name = 'BlackScrunchieSoft.MIDDEN',
    [string]$Publisher = 'CN=2649FE9B-5C30-4F98-8735-C0ACF4E81411',
    [string]$PublisherDisplay = ('Leon Willem Moln' + [char]0xE1 + 'r'), # this file is ASCII: Windows PowerShell would misread the letter
    [string]$DisplayName = 'MIDDEN',
    [string]$Version = '',
    [switch]$TestSign
)

$ErrorActionPreference = 'Stop'
$Source = (Resolve-Path $Source).ProviderPath
if (-not (Test-Path (Join-Path $Stage 'bin\midden.exe'))) { throw "no bin\midden.exe in ${Stage}: run tools\windows\build-windows.cmd first" }
New-Item -ItemType Directory -Force $Out | Out-Null

if (-not $Version) {
    $m = Select-String -Path (Join-Path $Source 'CMakeLists.txt') -Pattern 'project\(\s*midden\s+VERSION\s+(\d+)\.(\d+)\.(\d+)'
    if (-not $m) { throw 'no project(midden VERSION x.y.z) in CMakeLists.txt' }
    $g = $m.Matches[0].Groups
    $Version = '{0}.{1}.{2}.0' -f $g[1].Value, $g[2].Value, $g[3].Value
}

# The newest SDK's x64 tools.
$kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
$sdkBin = Get-ChildItem $kits -Directory -Filter '10.*' -ErrorAction SilentlyContinue |
    Sort-Object { [version]$_.Name } -Descending | ForEach-Object { Join-Path $_.FullName 'x64' } |
    Where-Object { Test-Path (Join-Path $_ 'makeappx.exe') } | Select-Object -First 1
if (-not $sdkBin) { throw "no Windows SDK with makeappx.exe under ${kits}: add a Windows 11 SDK in the Visual Studio Installer" }
$makeappx = Join-Path $sdkBin 'makeappx.exe'
$makepri = Join-Path $sdkBin 'makepri.exe'
$signtool = Join-Path $sdkBin 'signtool.exe'

# The VC runtime framework's MinVersion, from the SDK that ships it.
$vclibsMin = '14.0.33519.0'
$sdkManifest = Join-Path ${env:ProgramFiles(x86)} 'Microsoft SDKs\Windows Kits\10\ExtensionSDKs\Microsoft.VCLibs.Desktop\14.0\SDKManifest.xml'
if (Test-Path $sdkManifest) {
    $retail = ([xml](Get-Content $sdkManifest -Raw)).FileList.'FrameworkIdentity-Retail'
    if ($retail -match 'MinVersion\s*=\s*([\d.]+)') { $vclibsMin = $Matches[1] }
} else {
    Write-Output "warning: no $sdkManifest, VCLibs MinVersion stays $vclibsMin"
}

# 1. The layout.
$layout = Join-Path $Out 'layout'
if (Test-Path $layout) { Remove-Item $layout -Recurse -Force }
robocopy $Stage $layout /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy failed ($LASTEXITCODE)" }
$runtime = Get-ChildItem (Join-Path $layout 'bin') -File |
    Where-Object { $_.Name -match '^(vcruntime140.*|msvcp140.*|concrt140|vccorlib140|vcomp140)\.dll$' }
$runtime | ForEach-Object { Remove-Item $_.FullName -Force }
Write-Output "left out the VC runtime: $(($runtime | ForEach-Object Name) -join ', ')"
$tool = Join-Path $Build 'midden-msix-assets.exe'
if (-not (Test-Path $tool)) { throw "no ${tool}: build with -DMIDDEN_PACKAGING_TOOLS=ON (build-windows.cmd does)" }
$env:PATH = "$QtDir\bin;$env:PATH"
& $tool (Join-Path $Source 'resources\icons\midden.svg') (Join-Path $layout 'Assets')
if ($LASTEXITCODE -ne 0) { throw "midden-msix-assets failed ($LASTEXITCODE)" }

# 2. The manifest.
$utf8 = New-Object Text.UTF8Encoding $false
$text = [IO.File]::ReadAllText((Join-Path $Source 'packaging\windows\AppxManifest.xml.in'), $utf8)
$values = @{
    '@NAME@' = $Name; '@PUBLISHER@' = $Publisher; '@PUBLISHER_DISPLAY@' = $PublisherDisplay
    '@DISPLAY_NAME@' = $DisplayName; '@VERSION@' = $Version; '@VCLIBS_MIN@' = $vclibsMin
}
foreach ($k in $values.Keys) { $text = $text.Replace($k, [Security.SecurityElement]::Escape($values[$k])) }
if ($text -match '@[A-Z_]+@') { throw "manifest value not filled: $($Matches[0])" }
$manifest = Join-Path $layout 'AppxManifest.xml'
[IO.File]::WriteAllText($manifest, $text, $utf8)

# 3. resources.pri, then the package.
$priConfig = Join-Path $Out 'priconfig.xml'
& $makepri createconfig /cf $priConfig /dq en-US /pv 10.0.0 /o | Out-Null
if ($LASTEXITCODE -ne 0) { throw "makepri createconfig failed ($LASTEXITCODE)" }
& $makepri new /pr $layout /cf $priConfig /mn $manifest /of (Join-Path $layout 'resources.pri') /o | Out-Null
if ($LASTEXITCODE -ne 0) { throw "makepri new failed ($LASTEXITCODE)" }
$msix = Join-Path $Out ('midden-{0}-x64.msix' -f $Version)
& $makeappx pack /d $layout /p $msix /o | Out-Null
if ($LASTEXITCODE -ne 0) { throw "makeappx pack failed ($LASTEXITCODE)" }

# 4. A local test signature, only when asked for.
if ($TestSign) {
    $friendly = 'MIDDEN local test signing'
    $cert = Get-ChildItem Cert:\CurrentUser\My |
        Where-Object { $_.Subject -eq $Publisher -and $_.FriendlyName -eq $friendly -and $_.NotAfter -gt (Get-Date).AddDays(7) -and $_.HasPrivateKey } |
        Sort-Object NotAfter -Descending | Select-Object -First 1
    if (-not $cert) {
        $cert = New-SelfSignedCertificate -Type Custom -Subject $Publisher -KeyUsage DigitalSignature `
            -FriendlyName $friendly -CertStoreLocation 'Cert:\CurrentUser\My' -NotAfter (Get-Date).AddYears(1) `
            -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
        Write-Output "made a test certificate $($cert.Thumbprint) for $Publisher in Cert:\CurrentUser\My"
    }
    & $signtool sign /fd SHA256 /sha1 $cert.Thumbprint /s My $msix | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "signtool failed ($LASTEXITCODE)" }
    $cer = [IO.Path]::ChangeExtension($msix, '.cer')
    Export-Certificate -Cert $cert -FilePath $cer -Type CERT | Out-Null
    Write-Output "CERT $cer"
}
Write-Output ('MSIX {0} ({1:N1} MB)' -f $msix, ((Get-Item $msix).Length / 1MB))
