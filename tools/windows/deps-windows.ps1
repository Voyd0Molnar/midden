# Installs MIDDEN's build dependencies on Windows (run as Administrator, after VS 2022 Build Tools,
# Python + aqtinstall and Qt 6.8.3 msvc2022_64 are in place). Portable downloads only, no installers.
#   -Step tools : MinGit, vcpkg + libgit2/md4c/libstemmer, Qt modules qtpdf + qtmultimedia
#   -Step perl  : Strawberry Perl, portable, into C:\strawberry (needed by syntax-highlighting)
#   -Step apps  : pandoc (shipped in bin\tools), LibreOffice, whisper.cpp + the base model (for testing)
#   -Step kf6   : extra-cmake-modules + syntax-highlighting built into C:\kf6
# SPDX-License-Identifier: MPL-2.0
param([string]$Step = "tools", [string]$Log = "\\20.20.20.1\Out\midden\deps.log", [string]$Kf = "",
      [string]$QtMirror = "https://qt.mirror.constant.com/")
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"
New-Item -ItemType Directory -Force (Split-Path $Log) | Out-Null
Start-Transcript -Path $Log -Append | Out-Null
try {
  $dl = "C:\midden-deps"; New-Item -ItemType Directory -Force $dl | Out-Null
  if ($Step -eq "tools") {
    if (-not (Test-Path C:\MinGit\cmd\git.exe)) {
      $rel = Invoke-RestMethod https://api.github.com/repos/git-for-windows/git/releases/latest
      $a = $rel.assets | Where-Object { $_.name -match '^MinGit-[\d.]+-64-bit\.zip$' } | Select-Object -First 1
      "MinGit: $($a.name) $($a.size) bytes"
      Invoke-WebRequest $a.browser_download_url -OutFile "$dl\$($a.name)"
      Expand-Archive "$dl\$($a.name)" C:\MinGit -Force
    }
    $env:PATH = "C:\MinGit\cmd;$env:PATH"
    git --version
    if (-not (Test-Path C:\vcpkg\vcpkg.exe)) {
      if (-not (Test-Path C:\vcpkg\.git)) { git clone --depth 1 https://github.com/microsoft/vcpkg C:\vcpkg }
      & C:\vcpkg\bootstrap-vcpkg.bat -disableMetrics
    }
    & C:\vcpkg\vcpkg.exe search syntaxhighlighting
    & C:\vcpkg\vcpkg.exe search ecm
    & C:\vcpkg\vcpkg.exe install libgit2 md4c libstemmer tinyxml2 --triplet x64-windows
    if ($LASTEXITCODE) { throw "vcpkg install failed" }
    "VCPKG OK"
    $aqt = "C:\aqt-venv\Scripts\aqt.exe"
    $mods = & $aqt list-qt windows desktop --modules 6.8.3 win64_msvc2022_64
    "Qt modules: $mods"
    $want = @("qtpdf", "qtmultimedia") | Where-Object { $mods -match "\b$_\b" }
    # --noarchives: only the modules; without it aqt re-extracts qtbase over the Qt others use.
    # A fixed mirror: the redirector can hand out one that serves damaged archives.
    # aqt logs to stderr, which PowerShell 5.1 would turn into errors under "Stop".
    $ErrorActionPreference = "Continue"
    & $aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -m @want --noarchives -O C:\Qt -b $QtMirror 2>&1 | Out-Host
    $ErrorActionPreference = "Stop"
    if ($LASTEXITCODE) { throw "aqt failed" }
  }
  if ($Step -eq "perl") {
    # syntax-highlighting generates some definitions with Perl at build time: a portable copy.
    if (-not (Test-Path C:\strawberry\perl\bin\perl.exe)) {
      $rel = Invoke-RestMethod https://api.github.com/repos/StrawberryPerl/Perl-Dist-Strawberry/releases/latest
      $a = $rel.assets | Where-Object { $_.name -match '64bit-portable\.zip$' } | Select-Object -First 1
      "Perl: $($a.name) $($a.size) bytes"
      Invoke-WebRequest $a.browser_download_url -OutFile "$dl\$($a.name)"
      Expand-Archive "$dl\$($a.name)" C:\strawberry -Force
    }
    & C:\strawberry\perl\bin\perl.exe -v | Select-Object -First 2
  }
  if ($Step -eq "apps") {
    $gh = { param($repo, $pattern)
      $rel = Invoke-RestMethod "https://api.github.com/repos/$repo/releases/latest"
      $rel.assets | Where-Object { $_.name -match $pattern } | Select-Object -First 1 }
    # pandoc: shipped with MIDDEN (bin\tools), its licence beside the others.
    if (-not (Test-Path "$dl\tools\pandoc.exe")) {
      $a = & $gh "jgm/pandoc" 'windows-x86_64\.zip$'
      "pandoc: $($a.name) $($a.size) bytes"
      Invoke-WebRequest $a.browser_download_url -OutFile "$dl\$($a.name)"
      Expand-Archive "$dl\$($a.name)" "$dl\pandoc-unpacked" -Force
      New-Item -ItemType Directory -Force "$dl\tools", "$dl\pandoc-licence" | Out-Null
      $exe = Get-ChildItem -Recurse "$dl\pandoc-unpacked" -Filter pandoc.exe | Select-Object -First 1
      Copy-Item $exe.FullName "$dl\tools\pandoc.exe"
      Get-ChildItem $exe.DirectoryName -Filter "COPY*" | Copy-Item -Destination "$dl\pandoc-licence"
    }
    & "$dl\tools\pandoc.exe" --version | Select-Object -First 1
    # whisper.cpp (whisper-cli.exe) where MIDDEN looks for it.
    if (-not (Test-Path "C:\Program Files\whisper.cpp\whisper-cli.exe")) {
      # The tagged releases (v1.x) carry no files; the build releases (b1234) do.
      $a = (Invoke-RestMethod "https://api.github.com/repos/ggml-org/whisper.cpp/releases?per_page=10").assets |
           Where-Object { $_.name -eq "whisper-bin-x64.zip" } | Select-Object -First 1
      "whisper.cpp: $($a.name) $($a.size) bytes"
      Invoke-WebRequest $a.browser_download_url -OutFile "$dl\$($a.name)"
      Expand-Archive "$dl\$($a.name)" "$dl\whisper-unpacked" -Force
      $cli = Get-ChildItem -Recurse "$dl\whisper-unpacked" -Filter whisper-cli.exe | Select-Object -First 1
      New-Item -ItemType Directory -Force "C:\Program Files\whisper.cpp" | Out-Null
      Copy-Item "$($cli.DirectoryName)\*" "C:\Program Files\whisper.cpp" -Recurse -Force
    }
    $models = "$env:APPDATA\midden\MIDDEN\models"
    if (-not (Test-Path "$models\ggml-base.bin")) {
      New-Item -ItemType Directory -Force $models | Out-Null
      Invoke-WebRequest "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.bin" -OutFile "$models\ggml-base.bin"
    }
    "whisper model: $((Get-Item "$models\ggml-base.bin").Length) bytes"
    # LibreOffice, installed silently (MPL; no licence dialog).
    if (-not (Test-Path "C:\Program Files\LibreOffice\program\soffice.exe")) {
      $idx = (Invoke-WebRequest https://download.documentfoundation.org/libreoffice/stable/ -UseBasicParsing).Content
      $v = [regex]::Matches($idx, 'href="(\d+\.\d+\.\d+)/"') | ForEach-Object { $_.Groups[1].Value } |
           Sort-Object { [version]$_ } | Select-Object -Last 1
      $msi = "LibreOffice_${v}_Win_x86-64.msi"
      "LibreOffice: $msi"
      Invoke-WebRequest "https://download.documentfoundation.org/libreoffice/stable/$v/win/x86_64/$msi" -OutFile "$dl\$msi"
      "LibreOffice msi: $((Get-Item "$dl\$msi").Length) bytes"
      $p = Start-Process msiexec -ArgumentList "/i `"$dl\$msi`" /qn /norestart" -Wait -PassThru
      "msiexec exit $($p.ExitCode)"
    }
    Test-Path "C:\Program Files\LibreOffice\program\soffice.exe"
  }
  if ($Step -eq "kf6") {
    $index = (Invoke-WebRequest https://download.kde.org/stable/frameworks/ -UseBasicParsing).Content
    $vers = [regex]::Matches($index, 'href="(6\.\d+)/"') | ForEach-Object { $_.Groups[1].Value } | Sort-Object { [int]($_ -split '\.')[1] }
    "KF6 versions: $($vers -join ' ')"
    if (-not $Kf) { $Kf = $vers[-1] }
    "Using KF $Kf"
    foreach ($p in "extra-cmake-modules", "syntax-highlighting") {
      $f = "$p-$Kf.0.tar.xz"
      if (-not (Test-Path "$dl\$f")) { Invoke-WebRequest "https://download.kde.org/stable/frameworks/$Kf/$f" -OutFile "$dl\$f" }
      "$f $((Get-Item "$dl\$f").Length) bytes"
      tar -xf "$dl\$f" -C $dl
    }
  }
  "DEPS STEP $Step OK"
} catch { "DEPS FAILED: $_" } finally { Stop-Transcript | Out-Null }
