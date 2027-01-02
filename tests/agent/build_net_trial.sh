#!/bin/bash
# What a build VM can reach with the script of `updraftd proxmox-setup --builds`, on a real Linux in a container of its own:
#   UPDRAFT_BUILD_NET_SCRIPT=$DIR/updraft-vmbr2 build/mac-debug/tests/tst_proxmox_setup
#   cp tests/agent/build_net_trial.sh $DIR; docker run --rm --cap-add NET_ADMIN --cap-add SYS_ADMIN
#     --security-opt apparmor=unconfined -v $DIR:/t debian:13 bash /t/build_net_trial.sh
# Ends with 0 when each line says ok.
set -eu
apt-get update -qq >/dev/null; DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends iptables iproute2 dnsmasq-base busybox procps >/dev/null 2>&1
mount -o remount,rw /proc/sys
sed 's|/[^ ]*/dnsmasq --conf|/usr/sbin/dnsmasq --conf|' /t/updraft-vmbr2 > /updraft-vmbr2
bad=0
say() { printf '%-62s %s\n' "$1" "$2"; }
for n in home net vm; do ip netns add $n; ip netns exec $n ip link set lo up; done
# vmbr0: home LAN 192.168.1.0/24 and, behind a "router", the internet 203.0.113.0/24 (here on the same bridge)
ip link add vmbr0 type bridge; ip addr add 192.168.1.1/24 dev vmbr0; ip addr add 203.0.113.1/24 dev vmbr0; ip link set vmbr0 up
ip link add vmbr2 type bridge; ip addr add 10.30.0.1/24 dev vmbr2; ip link set vmbr2 up
join() { ip link add $1-h type veth peer name eth0 netns $1; ip link set $1-h master $2 up; ip netns exec $1 ip link set eth0 up; }
join home vmbr0; join net vmbr0; join vm vmbr2
ip netns exec home ip addr add 192.168.1.5/24 dev eth0; ip netns exec home ip route add default via 192.168.1.1
ip netns exec net ip addr add 203.0.113.9/24 dev eth0
listen() { ip netns exec $1 busybox nc -ll -p $2 -e /bin/echo hello & }
listen home 8443; listen home 22; listen net 443; busybox nc -ll -p 8006 -e /bin/echo hello &
sh /updraft-vmbr2 up; sh /updraft-vmbr2 up   # twice
say "rules after two runs, jumps in FORWARD" "$(iptables -S FORWARD | grep -c UPDRAFT)"
say "NAT rules" "$(iptables -t nat -S POSTROUTING | grep -c MASQ)"
cat > /udhcpc.sh <<'U'
#!/bin/sh
[ "$1" = bound ] && { ip addr add $ip/$mask dev $interface; ip route add default via $router; echo "$ip gw $router dns $dns" > /lease; }
exit 0
U
chmod +x /udhcpc.sh; ip netns exec vm busybox udhcpc -i eth0 -n -q -t 5 -s /udhcpc.sh >/dev/null 2>&1 || true
say "the VM's address" "$(cat /lease 2>/dev/null || echo none)"
try() { r=$(ip netns exec $1 timeout 3 busybox nc -w 2 $2 $3 </dev/null 2>/dev/null || true); [ "$r" = hello ] && r=reached || r=no; if [ $r = $4 ]; then ok=ok; else ok=WRONG; bad=1; fi; say "$1 -> $2:$3" "$r ($ok)"; }
try vm 203.0.113.9 443 reached
try vm 192.168.1.5 8443 reached
try vm 192.168.1.5 22 no
try vm 192.168.1.1 8006 no
try vm 10.30.0.1 8006 no
try vm 203.0.113.1 8006 no
VMIP=$(cut -d' ' -f1 /lease); listen vm 2222
try home $VMIP 2222 no
ip netns exec vm ip addr add 192.168.1.66/24 dev eth0
try vm 192.168.1.5 22 no
say "ipv6 on the bridge" "$(cat /proc/sys/net/ipv6/conf/vmbr2/disable_ipv6 2>/dev/null || echo none)"
sh /updraft-vmbr2 down; sleep 1
say "after down: rules left" "$(iptables-save | grep -c -e UPDRAFT -e MASQ || true)"
say "after down: dnsmasq" "$(pgrep -c dnsmasq || true)"
# The same ways without the rules, so that "no" above was the rules' doing.
ip netns exec vm ip addr del 192.168.1.66/24 dev eth0
try vm 192.168.1.5 22 reached
try vm 10.30.0.1 8006 reached
try home $VMIP 2222 reached
exit $bad
