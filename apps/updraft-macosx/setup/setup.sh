#!/bin/sh
# Puts Updraft on this Mac: sudo ./setup.sh config.jsn. Run it again for a new version; the records stay.
set -e
PATH=/usr/bin:/bin:/usr/sbin:/sbin
HERE=$(cd "$(dirname "$0")" && pwd)
TO="/Library/Application Support/Updraft"
JOB=/Library/LaunchDaemons/com.updraft.client.plist

# The folder with the programs for a system version: PowerPC and 32-bit Intel up to 10.8, 64-bit Intel from 10.9.
part() {
  case "$1" in
    10.[0-3]|10.[0-3].*) ;;
    10.[4-8]|10.[4-8].*) echo ppc-i386 ;;
    *) echo x86_64 ;;
  esac
}

[ "$(id -u)" = 0 ] || { echo "Run this with sudo." >&2; exit 1; }
[ "$(sysctl -n hw.optional.arm64 2>/dev/null)" != 1 ] || { echo "This Mac has Apple silicon: it runs the Updraft agent, not this client." >&2; exit 1; }
VERSION=$(sw_vers -productVersion)
FROM="$HERE/$(part "$VERSION")"
[ -f "$FROM/updraft-client" ] || { echo "There is no Updraft for Mac OS X $VERSION in this folder." >&2; exit 1; }
[ -f "$1" ] || [ -f "$TO/config.jsn" ] || { echo "usage: sudo ./setup.sh config.jsn" >&2; exit 2; }
[ ! -f "$JOB" ] || launchctl unload "$JOB" 2>/dev/null || true
# Everything here decides what root runs, so only root may change it.
mkdir -p "$TO"
chown root:wheel "$TO"; chmod 755 "$TO"
[ ! -f "$1" ] || install -o root -g wheel -m 600 "$1" "$TO/config.jsn"   # it may hold an enrollment code
install -o root -g wheel -m 755 "$FROM/updraft-client" "$TO/updraft-client"
install -o root -g wheel -m 644 "$FROM/roots.pem" "$TO/roots.pem"   # the authorities of today: the system's are old
install -o root -g wheel -m 644 "$HERE/com.updraft.client.plist" "$JOB"
rm -rf "$TO/Updraft Screen.app"   # shows the screen, from the session of whoever is signed in; the client starts it
cp -R "$FROM/Updraft Screen.app" "$TO/"
chown -R root:wheel "$TO/Updraft Screen.app"; chmod -R u=rwX,go=rX "$TO/Updraft Screen.app"
rm -rf /Applications/Updraft.app
cp -R "$FROM/Updraft.app" /Applications/
launchctl load -w "$JOB"
echo "Updraft is installed. It checks every hour and when the fleet has something; Updraft in Applications shows what it found."
