# Guia de Compilação e Instalação (`apc-ups-monitor`)

Este documento detalha todas as dependências, a configuração do serviço `apcupsd`, a compilação via **Meson + Ninja** e a integração com a área de trabalho (ícone na bandeja, atalho no menu e inicialização automática).

---

## 1. Dependências do Sistema

### O que o projeto usa
- **Compilador**: C++20 (`g++ >= 11` ou `clang++ >= 14`)
- **Build system**: `meson >= 0.60`, `ninja-build`, `pkgconf` / `pkg-config`
- **Bibliotecas (headers `-dev` para compilar)**:
  - `gtk4` (`>= 4.10`) — interface gráfica
  - `libadwaita-1` (`>= 1.4`) — componentes modernos GNOME / ZorinOS
  - `sqlite3` (`>= 3.35`) — histórico de amostras, energia e caixa-preta
  - `cairo` e `gio-2.0` (instalados automaticamente como dependências do GTK4)
- **Runtime (para executar)**:
  - `apcupsd` — daemon de comunicação USB/serial com o no-break APC
  - Extensão **AppIndicator / StatusNotifierItem** no painel (nativa no ZorinOS via `zorin-appindicator`, no Ubuntu via `ubuntu-appindicators`, ou extensão *AppIndicator and KStatusNotifierItem Support* no GNOME puro)

---

### Ubuntu 24.04 / ZorinOS 18.x / Debian 12+

```bash
sudo apt update
sudo apt install -y \
  g++ \
  meson \
  ninja-build \
  pkg-config \
  libgtk-4-dev \
  libadwaita-1-dev \
  libsqlite3-dev \
  apcupsd
```

### Fedora 40+

```bash
sudo dnf install -y \
  gcc-c++ \
  meson \
  ninja-build \
  pkgconf-pkg-config \
  gtk4-devel \
  libadwaita-devel \
  sqlite-devel \
  apcupsd
```

### Arch Linux / Manjaro

```bash
sudo pacman -S --needed \
  base-devel \
  meson \
  ninja \
  pkgconf \
  gtk4 \
  libadwaita \
  sqlite \
  apcupsd
```

---

## 2. Configurar o `apcupsd` (Obrigatório)

O aplicativo conversa diretamente com o servidor NIS do `apcupsd` em `127.0.0.1:3551`.

1. Edite `/etc/apcupsd/apcupsd.conf` (ex.: `sudo nano /etc/apcupsd/apcupsd.conf`) e garanta as seguintes diretivas para no-breaks USB:

```conf
UPSCABLE usb
UPSTYPE usb
DEVICE
NETSERVER on
NISIP 127.0.0.1
NISPORT 3551
```

*(Opcional: para capturar micro-oscilações mais rápido na caixa-preta, você pode reduzir `POLLTIME 60` para `POLLTIME 5` ou `POLLTIME 10`.)*

2. Em sistemas Debian/Ubuntu/ZorinOS, verifique se `/etc/default/apcupsd` possui:

```conf
ISCONFIGURED=yes
```

3. Habilite e reinicie o serviço:

```bash
sudo systemctl enable --now apcupsd
sudo systemctl restart apcupsd
apcaccess status
```

Se `apcaccess status` imprimir os dados do seu no-break (modelo, `LINEV`, `BCHARGE`, `LOADPCT`, etc.), o backend está pronto.

---

## 3. Compilar e Instalar

### Opção A — Instalação completa para o usuário atual (Recomendado)

O script `install-user.sh` compila o projeto em `build/`, instala o binário em `~/.local/bin/apc-ups-monitor`, os ícones SVG em `~/.local/share/icons/hicolor/`, o atalho do menu em `~/.local/share/applications/` e ativa a inicialização automática na bandeja em `~/.config/autostart/`:

```bash
git clone https://github.com/locossaurorex/apc-ups-monitor.git
cd apc-ups-monitor
chmod +x install-user.sh
./install-user.sh
```

Para executar imediatamente minimizado na bandeja:

```bash
~/.local/bin/apc-ups-monitor --background &
```

Ou abra pelo menu de aplicativos procurando por **Monitor de No-Break APC**.

---

### Opção B — Compilar manualmente (sem instalar)

```bash
meson setup build
ninja -C build
./build/apc-ups-monitor
```

---

### Opção C — Instalação global no sistema (`/usr/local`)

```bash
meson setup build
ninja -C build
sudo meson install -C build
```

---

## 4. Opções de Linha de Comando

- `--background` ou `-b`: inicia o aplicativo silenciosamente na bandeja do sistema sem abrir a janela principal.

---

## 5. Solução de Problemas

- **"Não foi possível conectar ao apcupsd em 127.0.0.1:3551"**:
  Verifique se o serviço está rodando com `sudo systemctl status apcupsd` e se `NETSERVER on` está ativo em `/etc/apcupsd/apcupsd.conf`.
- **O ícone não aparece ao lado do relógio**:
  Em GNOME puro (sem ZorinOS ou Ubuntu Dock), instale a extensão *AppIndicator and KStatusNotifierItem Support* (`gnome-shell-extension-appindicator`).
- **Erro ao abrir `apctest`**:
  O utilitário `apctest` precisa de acesso exclusivo à porta USB. O botão na aba **Autoteste e Saúde** já executa `sudo systemctl stop apcupsd && sudo apctest && sudo systemctl start apcupsd` no terminal.
