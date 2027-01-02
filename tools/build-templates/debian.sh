#!/bin/bash
# Makes the Debian (or Ubuntu) VM it runs in the template of a build pool (docs/build-pool.md). As root, in the VM:
#   bash debian.sh [--runner FILE --sha256 HEX] [PACKAGE...]
# PACKAGE: what your builds need, such as build-essential cmake. --runner: an archive of GitHub's runner you have already.
# A copy of the template waits for a registration from the VM's host, does one job with it and shuts down.
set -euo pipefail

say() { printf '== %s\n' "$*"; }
fail() { printf 'error: %s\n' "$*" >&2; exit 1; }

archive= sha256= packages=()
while [ $# -gt 0 ]; do
    case "$1" in
    --runner) archive=${2:?--runner needs a file}; shift 2 ;;
    --sha256) sha256=${2:?--sha256 needs a hash}; shift 2 ;;
    -*) sed -n '2,6p' "$0"; exit 2 ;;
    *) packages+=("$1"); shift ;;
    esac
done

[ "$(id -u)" = 0 ] || fail "run this as root"
[ -z "$archive" ] || [ -n "$sha256" ] || fail "--runner needs --sha256, too"
[ -d /run/systemd/system ] || fail "this needs a system with systemd"
command -v apt-get >/dev/null || fail "this is for Debian and Ubuntu"
case "$(dpkg --print-architecture)" in
amd64) kind=x64 ;;
arm64) kind=arm64 ;;
*) fail "GitHub has no runner for this processor" ;;
esac

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export DEBIAN_FRONTEND=noninteractive

say "Packages"
apt-get update -q
apt-get install -y -q --no-install-recommends qemu-guest-agent ca-certificates curl git jq tar "${packages[@]}"

if [ -z "$archive" ]; then
    say "GitHub's runner"
    curl -fsSL --proto '=https' -o "$work/release.json" https://api.github.com/repos/actions/runner/releases/latest
    version=$(jq -r '.tag_name | ltrimstr("v")' "$work/release.json")
    [[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "GitHub's answer names no version"
    name="actions-runner-linux-$kind-$version.tar.gz"
    sha256=$(jq -r --arg n "$name" '.assets[] | select(.name == $n) | .digest // "" | ltrimstr("sha256:")' "$work/release.json")
    archive="$work/$name"
    curl -fsSL --proto '=https' -o "$archive" "https://github.com/actions/runner/releases/download/v$version/$name"
fi

[[ "$sha256" =~ ^[0-9a-f]{64}$ ]] || fail "there is no SHA-256 to check the runner with"
printf '%s  %s\n' "$sha256" "$archive" | sha256sum -c --quiet - || fail "the runner is not the file its SHA-256 is for"

# A user without a password, without sudo, for the jobs.
id runner >/dev/null 2>&1 || useradd --create-home --shell /bin/bash runner
passwd -q -l runner
rm -rf /opt/runner
install -d -o runner -g runner -m 0755 /opt/runner
tar -xzf "$archive" -C /opt/runner --no-same-owner
[ -x /opt/runner/run.sh ] || fail "that archive holds no runner"
[ ! -x /opt/runner/bin/installdependencies.sh ] || /opt/runner/bin/installdependencies.sh
chown -R runner:runner /opt/runner

say "The service that takes one job"
install -d -m 0755 /usr/local/lib/updraft-build
cat > /usr/local/lib/updraft-build/one-job <<'JOB'
#!/bin/bash
# Waits for the registration the host writes, takes it away, and does one job with it as a user without rights.
set -u
file=/run/updraft-build/registration
last=
while :; do # whole once it stays the same for a second
    now=$(cat "$file" 2>/dev/null || true)
    [ -n "$now" ] && [ "$now" = "$last" ] && break
    last=$now
    sleep 1
done
rm -f "$file"
cd /opt/runner || exit 1
export ACTIONS_RUNNER_INPUT_JITCONFIG=$now # not an argument, which every process could read
export HOME=/home/runner USER=runner LOGNAME=runner LANG=C.UTF-8
exec setpriv --reuid runner --regid runner --init-groups --inh-caps=-all --bounding-set=-all --no-new-privs ./run.sh
JOB
chmod 0755 /usr/local/lib/updraft-build/one-job

# The folder is there before the guest agent answers: the host writes as soon as it does.
echo 'd /run/updraft-build 0700 root root -' > /etc/tmpfiles.d/updraft-build.conf
cat > /etc/systemd/system/updraft-build.service <<'UNIT'
[Unit]
Description=One build for GitHub, then off
After=network-online.target systemd-tmpfiles-setup.service
Wants=network-online.target

[Service]
ExecStart=/usr/local/lib/updraft-build/one-job
ExecStopPost=/bin/systemctl --no-block poweroff
Restart=no
KillMode=control-group

[Install]
WantedBy=multi-user.target
UNIT
# Enabled, not started: it begins with the next start, which is a copy's.
systemctl daemon-reload
systemctl enable -q updraft-build.service
systemctl enable -q qemu-guest-agent.service 2>/dev/null || true # started by its device

say "Nothing that gets in a build's way, and nothing every copy would share"
systemctl disable -q --now apt-daily.timer apt-daily-upgrade.timer unattended-upgrades.service 2>/dev/null || true
apt-get clean
rm -rf /var/lib/apt/lists/* /opt/runner/_diag /opt/runner/_work
rm -f /etc/ssh/ssh_host_*_key /etc/ssh/ssh_host_*_key.pub /var/lib/systemd/random-seed
[ ! -e /lib/systemd/system/ssh.service ] || systemctl disable -q ssh.service ssh.socket 2>/dev/null || true
: > /etc/machine-id
rm -f /var/lib/dbus/machine-id
journalctl -q --rotate --vacuum-size=1M 2>/dev/null || true

say "Done. Now shut it down (poweroff) and make it a template on the host: qm template NUMBER"
