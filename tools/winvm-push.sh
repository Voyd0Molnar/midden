#!/bin/sh
# Copies the working tree (or one commit) into a fresh folder on the WinBoat VM share, with
# go.cmd next to it; prints the folder name. Run in Windows as \\20.20.20.1\Data\<name>\go.cmd.
# The VM is shared with other projects: ask whoever has it before typing into it.
# SPDX-License-Identifier: MPL-2.0
set -e
n=midden-$(date +%H%M%S)
cd "$(dirname "$0")/.."
podman exec WinBoat mkdir -p /tmp/smb/$n 2>/dev/null
if [ -n "$1" ]; then
  git archive --format=tar "$1" | podman exec -i WinBoat tar -xf - -C /tmp/smb/$n 2>/dev/null
else
  git ls-files -co --exclude-standard -z | tar --null -T - -cf - | podman exec -i WinBoat tar -xf - -C /tmp/smb/$n 2>/dev/null
fi
printf '@echo off\r\ncall "%%~dp0tools\\windows\\build-windows.cmd" > %%TEMP%%\\midden.log 2>&1\r\nfindstr /i /c:": error" /c:"LNK" /c:"tests passed" /c:"Failed" /c:"TESTS EXIT" /c:"not found" %%TEMP%%\\midden.log\r\n' |
  podman exec -i WinBoat sh -c "cat > /tmp/smb/$n/go.cmd" 2>/dev/null
podman exec WinBoat sh -c 'cd /tmp/smb && ls -dt midden-* 2>/dev/null | tail -n +3 | xargs -r rm -rf' || true
# Samba can keep serving Windows an old listing of the share (seen after a config reload):
# reopened, so the new folder is there. Only while nothing runs from the share.
podman exec WinBoat smbcontrol all close-share Data 2>/dev/null || true
echo $n
