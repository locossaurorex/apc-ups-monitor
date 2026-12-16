# Monitor de No-Break APC (GTK4 / Libadwaita)

Aplicativo nativo para Linux em **C++20 + GTK4 + Libadwaita + Cairo + SQLite3** para monitorar no-breaks APC com visual integrado ao ZorinOS / Ubuntu / GNOME.

Conversa diretamente com o protocolo NIS do `apcupsd` (`127.0.0.1:3551`) e lê o histórico de eventos em `/var/log/apcupsd.events` — funcionando como uma alternativa moderna e muito mais informativa ao antigo `gapcmon` e ao PowerChute do Windows.

---

## Recursos Principais

- **Status Atual**: cards de Fonte de Energia, Carga da Bateria (`%` e Volts reais), Tempo Estimado de Autonomia, Carga em Watts e `%` com barra colorida, tensão AC com faixa de comutação (`LOTRANS`–`HITRANS`), última transferência e autoteste.
- **Gráficos ao Vivo (Cairo)**: curvas em tempo real gravadas em SQLite (`~/.local/share/apc-ups-monitor/history.db`) para **Tensão AC (V)** (com linhas de subtensão/sobretensão), **Potência (W)**, **Tensão da Bateria (V)** e **Carga (%)** em janelas de 5 min, 1 h, 6 h e 24 h.
- **Detector de Quedas Bruscas e Caixa-Preta**:
  - Registra automaticamente quedas/picos súbitos de tensão AC, afundamento de tensão da bateria, queda de autonomia, saltos de carga e perda USB com flush imediato no SQLite.
  - Detecta reinícios abruptos do sistema e preserva a última leitura antes do corte.
- **Performance e Eventos**: contadores e linha do tempo traduzida de `/var/log/apcupsd.events`.
- **Utilização de Energia**: integração real em **kWh**, custo em **R$**, emissões de **CO₂**, projeção mensal e equivalências com tarifa editável.
- **Autoteste e Saúde**: diagnóstico automático de anomalias e atalho seguro para executar `apctest` no terminal.
- **Integração com ZorinOS / GNOME**:
  - Ícone nativo na bandeja (`StatusNotifierItem` + `DBusMenu`) exibindo o consumo atual em Watts e menu rápido.
  - Botão de **Silenciar Notificações** sincronizado entre barra superior, menu da bandeja e configurações.
  - Modo `--background` e inicialização automática com o sistema.

---

## Como Compilar e Instalar

Veja o guia completo com todas as dependências por distribuição e configuração do `apcupsd` em **[BUILD.md](BUILD.md)**.

Resumo rápido (Ubuntu 24.04 / ZorinOS 18.x):

```bash
sudo apt install -y g++ meson ninja-build pkg-config libgtk-4-dev libadwaita-1-dev libsqlite3-dev apcupsd
git clone https://github.com/locossaurorex/apc-ups-monitor.git
cd apc-ups-monitor
./install-user.sh
```

---

## Licença

Distribuído sob a licença **MIT**. Veja [LICENSE](LICENSE) para mais detalhes.
