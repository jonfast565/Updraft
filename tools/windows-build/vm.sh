#!/usr/bin/env bash
# The Windows build VM on a Mac: QEMU, no password anywhere, reachable from this Mac only and with one SSH key (docs/windows.md).
#   vm.sh new WINDOWS.iso VIRTIO-WIN.iso   makes it and lets Windows Setup run, 20 to 30 minutes
#   vm.sh tools                            Build Tools, Git, vcpkg and Qt, about an hour. Accepts their licences for you.
#   vm.sh start | stop | screen FILE.png | ssh [COMMAND]
#   vm.sh send                             only copies this checkout to C:\src
#   vm.sh build                            builds and tests this checkout there; what it made comes to build/windows/
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="${UPDRAFT_SOURCE:-$(cd "$HERE/../.." && pwd)}"   # tools/release sends another checkout
VM="${UPDRAFT_BUILD_VM:-$HOME/VMs/updraft-build-win}"
PORT="${UPDRAFT_BUILD_PORT:-2299}"
FW="${UPDRAFT_BUILD_FIRMWARE:-/Applications/UTM.app/Contents/Resources/qemu}"   # Homebrew's own crashes with Windows

ask() { printf '%s\n' "$1" | nc -U -w1 "$VM/monitor.sock" 2>/dev/null || true; }
on() { ssh -i "$VM/ssh/id_ed25519" -p "$PORT" -o ConnectTimeout=5 -o ServerAliveInterval=30 -o StrictHostKeyChecking=accept-new -o UserKnownHostsFile="$VM/ssh/known" -o LogLevel=ERROR build@127.0.0.1 "$@"; }
until_up() { for _ in $(seq 1 "$1"); do on "exit 0" 2>/dev/null </dev/null && return 0; sleep 5; done; echo "The VM doesn't answer. A picture of its screen: $0 screen FILE.png" >&2; return 1; }

run() {   # more QEMU arguments
  cd "$VM"
  nohup qemu-system-aarch64 -name updraft-build-win -M virt,highmem=on -accel hvf -cpu host -smp "${CPUS:-8}" -m "${MEMORY:-12288}" \
    -drive if=pflash,format=raw,readonly=on,file="$FW/edk2-aarch64-code.fd" -drive if=pflash,format=raw,file=vars.fd \
    -device qemu-xhci -device usb-kbd -device usb-tablet -device ramfb -display none \
    -drive if=none,id=disk,format=qcow2,file=disk.qcow2,discard=unmap,detect-zeroes=unmap -device nvme,drive=disk,serial=updraft,bootindex=1 \
    -netdev "user,id=n,hostfwd=tcp:127.0.0.1:$PORT-:22" -device virtio-net-pci,netdev=n \
    -monitor unix:monitor.sock,server,nowait -rtc base=utc "$@" >qemu.log 2>&1 &
}

cd_drive() { printf '%s\n' -drive "if=none,id=$1,media=cdrom,readonly=on,file.locking=off,file.filename=$2" -device "usb-storage,drive=$1${3:-}"; }

new() {
  [ -e "$VM/disk.qcow2" ] && { echo "There is a VM in $VM already" >&2; exit 1; }
  local windows virtio seed; windows="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; virtio="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
  seed="$VM/seed"; mkdir -p "$seed" "$VM/ssh"; chmod 700 "$VM/ssh"
  [ -f "$VM/ssh/id_ed25519" ] || ssh-keygen -q -t ed25519 -N '' -C updraft-build-win -f "$VM/ssh/id_ed25519"
  sed 's/$/\r/' "$HERE/autounattend.xml" > "$seed/autounattend.xml"
  sed "s|@KEY@|$(cat "$VM/ssh/id_ed25519.pub")|; s/\$/\r/" "$HERE/first-logon.cmd" > "$seed/first-logon.cmd"
  rm -f "$VM/seed.iso"; hdiutil makehybrid -quiet -iso -joliet -default-volume-name SEED -o "$VM/seed.iso" "$seed"
  cp "$FW/edk2-arm-vars.fd" "$VM/vars.fd"; truncate -s 64M "$VM/vars.fd"
  qemu-img create -q -f qcow2 "$VM/disk.qcow2" 100G
  local more=(); while IFS= read -r a; do more+=("$a"); done < <(cd_drive win "$windows" ,bootindex=2; cd_drive seed "$VM/seed.iso"; cd_drive drivers "$virtio")
  run "${more[@]}"
  for _ in $(seq 1 16); do sleep 1; ask "sendkey ret"; done   # "Press any key to boot from CD"
  until_up 480
  echo "Windows is there. Next: $0 tools"
}

# A build says that it uses the VM, and nobody else then stops it: several people or sessions share this one machine.
used() { local by; by="$(cat "$VM/used-by" 2>/dev/null)" && [ "$by" != "${UPDRAFT_VM_USER:-}" ] && kill -0 "$by" 2>/dev/null; }

stop() {
  if used; then echo "A build is using the VM (process $(cat "$VM/used-by")); it isn't stopped" >&2; return 1; fi
  on "shutdown /s /t 0" 2>/dev/null || true
  for _ in $(seq 1 450); do [ -z "$(ask 'info status')" ] && return 0; sleep 2; done   # it may install updates first
  echo "Windows doesn't shut down. To switch it off: echo quit | nc -U $VM/monitor.sock" >&2; return 1
}

screen() { ask "screendump $VM/screen.ppm" >/dev/null; sleep 1; sips -s format png "$VM/screen.ppm" --out "$1" >/dev/null; }

# This checkout to C:\src: what git knows and what is new. Only what changed is built again (take.ps1).
send() {
  cd "$ROOT"
  on '(if exist C:\src.new rmdir /s /q C:\src.new) & mkdir C:\src.new'
  git ls-files -co --exclude-standard | while IFS= read -r f; do [ -f "$f" ] && printf '%s\n' "$f"; done \
    | COPYFILE_DISABLE=1 tar --no-xattrs -cf - -T - | on 'tar -xf - -C C:\src.new'
  on 'powershell -NoProfile -ExecutionPolicy Bypass -File C:\src.new\tools\windows-build\take.ps1 && rmdir /s /q C:\src.new'
}

fetch() { mkdir -p "$ROOT/build/windows"; on 'tar -cf - -C C:\out .' | tar -xf - -C "$ROOT/build/windows"; }

case "${1:-}" in
  new) [ $# = 3 ] || { sed -n '2,8p' "$0"; exit 2; }; new "$2" "$3" ;;
  tools) until_up 60; on 'mkdir C:\updraft-build 2>nul & exit 0'; at="$(mktemp -d)"; sed 's/$/\r/' "$HERE/bootstrap.cmd" > "$at/bootstrap.cmd"; tar -cf - -C "$at" bootstrap.cmd | on 'tar -xf - -C C:\updraft-build'; on 'C:\updraft-build\bootstrap.cmd' ;;
  start) run; until_up 60 ;;
  stop) stop ;;
  screen) screen "$2" ;;
  ssh) shift; on "$@" ;;
  send) until_up 60; send ;;
  build) until_up 60; if used; then echo "A build is using the VM already" >&2; exit 1; fi; export UPDRAFT_VM_USER=$$; echo $$ > "$VM/used-by"; send; status=0; on 'C:\src\tools\windows-build\build.cmd' || status=$?; fetch; exit $status ;;
  *) sed -n '2,8p' "$0"; exit 2 ;;
esac
