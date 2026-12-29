#!/bin/bash
# Puts the stand-in (club.py) in brumm.club's place on this Mac, and makes sure of it before anything else starts:
# whatever opens brumm.club in a simulator from here on reaches the stand-in or nothing. For a throwaway cloud Mac only.
#
#   ios-try/club.sh <out>      prints the certificate every simulator has to trust (simctl keychain … add-root-cert)
set -euo pipefail
OUT=$1
HERE=$(cd "$(dirname "$0")" && pwd)
DIR=$(mktemp -d)

openssl req -x509 -newkey rsa:2048 -nodes -keyout "$DIR/root.key" -out "$DIR/root.pem" -days 30 -subj "/CN=Stand-in root" \
  -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign" 2>/dev/null
openssl req -newkey rsa:2048 -nodes -keyout "$DIR/club.key" -out "$DIR/club.csr" -subj "/CN=brumm.club" 2>/dev/null
printf 'subjectAltName=DNS:brumm.club\nextendedKeyUsage=serverAuth\nbasicConstraints=CA:FALSE\n' >"$DIR/ext"
openssl x509 -req -in "$DIR/club.csr" -CA "$DIR/root.pem" -CAkey "$DIR/root.key" -CAcreateserial -days 30 -sha256 -extfile "$DIR/ext" -out "$DIR/club.pem" 2>/dev/null
cat "$DIR/club.key" >>"$DIR/club.pem"

real=$(dig +short brumm.club A brumm.club AAAA | grep -E '^[0-9a-f.:]+$' || true)
printf '127.0.0.1 brumm.club\n::1 brumm.club\n' | sudo tee -a /etc/hosts >/dev/null
sudo dscacheutil -flushcache
sudo killall -HUP mDNSResponder
for ip in $real; do # and the real one is out of reach, for whatever asks for the address some other way
  if [[ $ip == *:* ]]; then sudo route -n add -inet6 -host "$ip" ::1 -blackhole; else sudo route -n add -host "$ip" 127.0.0.1 -blackhole; fi >&2
done
sudo touch "$OUT/club.txt"
sudo chmod 666 "$OUT/club.txt"
sudo nohup python3 -I "$HERE/club.py" 443 "$DIR/club.pem" "$OUT" >"$OUT/club.err" 2>&1 &
for _ in $(seq 20); do
  if curl -s --max-time 5 --cacert "$DIR/root.pem" https://brumm.club/stand-in | grep -q "stand-in"; then
    for ip in $real; do
      if nc -z -G 5 "$ip" 443 2>/dev/null; then echo "the real brumm.club is still in reach at $ip" >&2; exit 1; fi
    done
    echo "$DIR/root.pem"
    exit 0
  fi
  sleep 1
done
echo "the stand-in for brumm.club did not come up" >&2
cat "$OUT/club.err" >&2
exit 1
