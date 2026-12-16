#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "Compilando apc-ups-monitor..."
if [ ! -d "$SCRIPT_DIR/build" ]; then
  meson setup "$SCRIPT_DIR/build" "$SCRIPT_DIR"
fi
ninja -C "$SCRIPT_DIR/build"

BIN_DIR="$HOME/.local/bin"
SHARE_DIR="$HOME/.local/share/apc-ups-monitor"
APP_DIR="$HOME/.local/share/applications"
AUTOSTART_DIR="$HOME/.config/autostart"
ICON_APPS_DIR="$HOME/.local/share/icons/hicolor/scalable/apps"
ICON_STATUS_DIR="$HOME/.local/share/icons/hicolor/scalable/status"

mkdir -p "$BIN_DIR" "$SHARE_DIR" "$APP_DIR" "$AUTOSTART_DIR" "$ICON_APPS_DIR" "$ICON_STATUS_DIR"

install -m 0755 "$SCRIPT_DIR/build/apc-ups-monitor" "$BIN_DIR/apc-ups-monitor"
install -m 0644 "$SCRIPT_DIR/data/style.css" "$SHARE_DIR/style.css"
install -m 0644 "$SCRIPT_DIR/data/icons/apc-ups-monitor.svg" "$ICON_APPS_DIR/apc-ups-monitor.svg"
install -m 0644 "$SCRIPT_DIR/data/icons/apc-ups-online.svg" "$ICON_STATUS_DIR/apc-ups-online.svg"
install -m 0644 "$SCRIPT_DIR/data/icons/apc-ups-warn.svg" "$ICON_STATUS_DIR/apc-ups-warn.svg"
install -m 0644 "$SCRIPT_DIR/data/icons/apc-ups-battery.svg" "$ICON_STATUS_DIR/apc-ups-battery.svg"
install -m 0644 "$SCRIPT_DIR/data/icons/apc-ups-offline.svg" "$ICON_STATUS_DIR/apc-ups-offline.svg"

cat > "$APP_DIR/br.com.apc.UpsMonitor.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Monitor de No-Break APC
GenericName=Monitor de No-Break
Comment=Monitora tensão, carga, bateria, gráficos e eventos do no-break APC
Exec=$BIN_DIR/apc-ups-monitor
Icon=apc-ups-monitor
Terminal=false
Categories=System;Monitor;Utility;
Keywords=ups;nobreak;apc;energia;bateria;apcupsd;
StartupWMClass=br.com.apc.UpsMonitor
EOF

cat > "$AUTOSTART_DIR/apc-ups-monitor.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Monitor de No-Break APC
Comment=Monitora o no-break APC na bandeja do sistema
Exec=$BIN_DIR/apc-ups-monitor --background
Icon=apc-ups-monitor
Terminal=false
Categories=System;Monitor;Utility;
X-GNOME-Autostart-enabled=true
EOF

if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  gtk-update-icon-cache -f -t "$HOME/.local/share/icons/hicolor" >/dev/null 2>&1 || true
fi
if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database "$APP_DIR" >/dev/null 2>&1 || true
fi

echo "Instalação concluída!"
echo "  Binário:   $BIN_DIR/apc-ups-monitor"
echo "  Menu:      $APP_DIR/br.com.apc.UpsMonitor.desktop"
echo "  Autostart: $AUTOSTART_DIR/apc-ups-monitor.desktop"
