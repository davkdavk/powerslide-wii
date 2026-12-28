#!/bin/sh
# Installs or updates the Powerslide server on a Linux machine with systemd, such as an Orange Pi:  sudo sh install.sh
# To take it off again:  sudo sh install.sh remove
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
PLACE=/opt/powerslide-server
UNIT=/etc/systemd/system/powerslide.service

[ "$(id -u)" = 0 ] || { echo "Run it like this:  sudo sh install.sh"; exit 1; }
command -v systemctl >/dev/null || { echo "This machine has no systemd. Start the server by hand:  python3 powerslide_server.py"; exit 1; }

if [ "$1" = remove ]; then
	systemctl disable --now powerslide 2>/dev/null || true
	rm -rf "$UNIT" "$PLACE"
	systemctl daemon-reload
	echo "The Powerslide server is gone."
	exit 0
fi

if ! command -v python3 >/dev/null; then
	echo "Installing Python"
	apt-get update && apt-get install -y python3
fi
python3 -c 'import sys; sys.exit(sys.version_info < (3, 7))' || { echo "It needs Python 3.7 or later."; exit 1; }

mkdir -p "$PLACE"
cp "$HERE/powerslide_server.py" "$PLACE/"
# An update leaves the settings alone.
[ -f "$PLACE/server.ini" ] || cp "$HERE/server.ini" "$PLACE/"
chmod 755 "$PLACE"
chmod 644 "$PLACE/powerslide_server.py" "$PLACE/server.ini"

cat > "$UNIT" <<END
[Unit]
Description=Powerslide server
After=network-online.target
Wants=network-online.target

[Service]
ExecStart=$(command -v python3) $PLACE/powerslide_server.py $PLACE/server.ini
Restart=always
RestartSec=5
DynamicUser=yes
StateDirectory=powerslide
ProtectHome=yes
MemoryMax=256M

[Install]
WantedBy=multi-user.target
END

# Only where a firewall is on.
if command -v ufw >/dev/null && ufw status | grep -q "Status: active"; then
	ufw allow 8800/tcp && ufw allow 8800/udp && ufw allow 8700/udp && ufw allow 8080/tcp
fi

systemctl daemon-reload
systemctl enable powerslide >/dev/null 2>&1
systemctl restart powerslide
sleep 2
if systemctl is-active --quiet powerslide; then
	IP=$(hostname -I 2>/dev/null | cut -d' ' -f1)
	echo
	echo "The Powerslide server is running, and will start with this machine."
	echo "Its address:  $IP"
	echo "As a number:  $(python3 -c "import ipaddress; print(int(ipaddress.ip_address('$IP')))")   (for Powerslide Remake on Linux, which can't type dots)"
	echo "Who is on:    http://$IP:8080"
	echo "Settings:     $PLACE/server.ini"
else
	echo "It did not start. This is what it said:"
	journalctl -u powerslide -n 15 --no-pager
	exit 1
fi
