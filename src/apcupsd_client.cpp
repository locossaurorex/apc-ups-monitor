#include "apcupsd_client.hpp"

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace apc {

namespace {

std::string trim(const std::string& s) {
  size_t start = 0;
  while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
    ++start;
  }
  size_t end = s.size();
  while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
    --end;
  }
  return s.substr(start, end - start);
}

std::string to_upper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::toupper(c));
  });
  return s;
}

double parse_leading_double(const std::string& s, double fallback = 0.0) {
  try {
    size_t idx = 0;
    double val = std::stod(s, &idx);
    if (idx > 0 && std::isfinite(val)) return val;
  } catch (...) {
  }
  return fallback;
}

int parse_leading_int(const std::string& s, int fallback = 0) {
  try {
    size_t idx = 0;
    int val = std::stoi(s, &idx);
    if (idx > 0) return val;
  } catch (...) {
  }
  return fallback;
}

bool read_exact(int fd, void* buf, size_t len) {
  auto* ptr = static_cast<unsigned char*>(buf);
  size_t total = 0;
  while (total < len) {
    ssize_t n = ::recv(fd, ptr + total, len - total, 0);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      return false;
    }
    total += static_cast<size_t>(n);
  }
  return true;
}

bool write_exact(int fd, const void* buf, size_t len) {
  const auto* ptr = static_cast<const unsigned char*>(buf);
  size_t total = 0;
  while (total < len) {
    ssize_t n = ::send(fd, ptr + total, len - total, MSG_NOSIGNAL);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      return false;
    }
    total += static_cast<size_t>(n);
  }
  return true;
}

bool contains_token(const std::string& haystack, const std::string& token) {
  std::string up = to_upper(haystack);
  std::istringstream iss(up);
  std::string word;
  while (iss >> word) {
    if (word == token) return true;
  }
  return false;
}

}  // namespace

bool UpsStatus::is_online() const { return contains_token(status_raw, "ONLINE"); }
bool UpsStatus::is_on_battery() const { return contains_token(status_raw, "ONBATT"); }
bool UpsStatus::is_low_battery() const { return contains_token(status_raw, "LOWBATT"); }
bool UpsStatus::is_overload() const { return contains_token(status_raw, "OVERLOAD"); }
bool UpsStatus::is_replace_batt() const { return contains_token(status_raw, "REPLACEBATT"); }
bool UpsStatus::is_comm_lost() const { return contains_token(status_raw, "COMMLOST"); }
bool UpsStatus::is_charging() const {
  return is_online() && batt_charge_pct > 0.0 && batt_charge_pct < 99.5;
}

ApcupsdClient::ApcupsdClient(std::string host, int port)
    : host_(std::move(host)), port_(port) {}

void ApcupsdClient::set_endpoint(const std::string& host, int port) {
  host_ = host;
  port_ = port;
}

UpsStatus ApcupsdClient::query_status() const {
  UpsStatus st;

  struct addrinfo hints {};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;

  struct addrinfo* res = nullptr;
  std::string port_str = std::to_string(port_);
  int gai = ::getaddrinfo(host_.c_str(), port_str.c_str(), &hints, &res);
  if (gai != 0 || !res) {
    st.error_message = std::string("Falha ao resolver endereço ") + host_ + ": " +
                       ::gai_strerror(gai);
    return st;
  }

  int fd = -1;
  int last_errno = 0;
  for (auto* p = res; p != nullptr; p = p->ai_next) {
    fd = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (fd < 0) {
      last_errno = errno;
      continue;
    }

    struct timeval tv {};
    tv.tv_sec = 2;
    tv.tv_usec = 0;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    if (::connect(fd, p->ai_addr, p->ai_addrlen) == 0) {
      break;
    }
    last_errno = errno;
    ::close(fd);
    fd = -1;
  }
  ::freeaddrinfo(res);

  if (fd < 0) {
    st.error_message = "Não foi possível conectar ao apcupsd em " + host_ + ":" +
                       port_str + " (" + std::strerror(last_errno) +
                       "). Verifique se o serviço apcupsd está ativo.";
    return st;
  }

  // NIS protocol: 2-byte big-endian length + ASCII command ("status")
  const char cmd[] = "status";
  uint16_t cmd_len = htons(static_cast<uint16_t>(sizeof(cmd) - 1));
  if (!write_exact(fd, &cmd_len, sizeof(cmd_len)) ||
      !write_exact(fd, cmd, sizeof(cmd) - 1)) {
    ::close(fd);
    st.error_message = "Erro ao enviar comando NIS ao apcupsd.";
    return st;
  }

  std::vector<std::string> lines;
  while (true) {
    uint16_t net_len = 0;
    if (!read_exact(fd, &net_len, sizeof(net_len))) {
      break;
    }
    uint16_t msg_len = ntohs(net_len);
    if (msg_len == 0) {
      break;
    }
    if (msg_len > 4096) {
      ::close(fd);
      st.error_message = "Resposta NIS inválida (pacote muito grande).";
      return st;
    }
    std::string buf(msg_len, '\0');
    if (!read_exact(fd, buf.data(), msg_len)) {
      break;
    }
    lines.push_back(std::move(buf));
  }
  ::close(fd);

  if (lines.empty()) {
    st.error_message = "O serviço apcupsd não retornou dados.";
    return st;
  }

  st.connected = true;

  for (const auto& line : lines) {
    auto colon = line.find(':');
    if (colon == std::string::npos) continue;
    std::string key = trim(line.substr(0, colon));
    std::string val = trim(line.substr(colon + 1));
    if (key.empty() || key == "END APC") continue;

    st.raw_fields.emplace_back(key, val);

    if (key == "UPSNAME") st.ups_name = val;
    else if (key == "MODEL") st.model = val;
    else if (key == "SERIALNO") st.serial_no = val;
    else if (key == "DRIVER") st.driver = val;
    else if (key == "CABLE") st.cable = val;
    else if (key == "VERSION") st.version = val;
    else if (key == "HOSTNAME") st.hostname = val;
    else if (key == "STARTTIME") st.start_time = val;
    else if (key == "DATE") st.apc_date = val;
    else if (key == "BATTDATE") st.batt_date = val;
    else if (key == "STATUS") st.status_raw = val;
    else if (key == "LASTXFER") st.last_xfer_raw = val;
    else if (key == "SELFTEST") st.self_test_raw = val;
    else if (key == "SENSE") st.sense_raw = val;
    else if (key == "ALARMDEL") st.alarm_del_raw = val;
    else if (key == "STATFLAG") st.stat_flag = val;
    else if (key == "XOFFBATT") st.xoff_batt = val;
    else if (key == "LINEV") st.line_v = parse_leading_double(val);
    else if (key == "OUTPUTV") {
      st.output_v = parse_leading_double(val);
      st.has_output_v = true;
    } else if (key == "LINEFREQ") {
      st.line_freq = parse_leading_double(val);
      st.has_line_freq = true;
    } else if (key == "ITEMP") {
      st.internal_temp = parse_leading_double(val);
      st.has_internal_temp = true;
    } else if (key == "LOADPCT") st.load_pct = parse_leading_double(val);
    else if (key == "NOMPOWER") st.nom_power_w = parse_leading_double(val);
    else if (key == "BCHARGE") st.batt_charge_pct = parse_leading_double(val);
    else if (key == "TIMELEFT") st.time_left_min = parse_leading_double(val);
    else if (key == "BATTV") st.batt_v = parse_leading_double(val);
    else if (key == "NOMBATTV") st.nom_batt_v = parse_leading_double(val);
    else if (key == "NOMINV") st.nom_in_v = parse_leading_double(val);
    else if (key == "LOTRANS") st.lo_trans_v = parse_leading_double(val);
    else if (key == "HITRANS") st.hi_trans_v = parse_leading_double(val);
    else if (key == "MBATTCHG") st.min_batt_chg_pct = parse_leading_double(val);
    else if (key == "MINTIMEL") st.min_time_left_min = parse_leading_double(val);
    else if (key == "MAXTIME") st.max_time_sec = parse_leading_int(val);
    else if (key == "NUMXFERS") st.num_xfers = parse_leading_int(val);
    else if (key == "TONBATT") st.ton_batt_sec = parse_leading_int(val);
    else if (key == "CUMONBATT") st.cum_on_batt_sec = parse_leading_int(val);
  }

  if (st.nom_power_w > 0.0) {
    st.load_watts = st.nom_power_w * (st.load_pct / 100.0);
  }

  return st;
}

std::vector<UpsEvent> ApcupsdClient::read_events_file(const std::string& path,
                                                      size_t max_entries) const {
  std::vector<UpsEvent> events;
  std::ifstream in(path);
  if (!in.is_open()) return events;

  std::string line;
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.size() < 26) continue;

    // Typical format: "2026-12-11 19:37:00 -0300  Communications with UPS lost."
    std::string ts_part = line.substr(0, 19);
    std::tm tm_val {};
    std::istringstream ts_ss(ts_part);
    ts_ss >> std::get_time(&tm_val, "%Y-%m-%d %H:%M:%S");
    if (ts_ss.fail()) continue;
    tm_val.tm_isdst = -1;
    std::time_t epoch = std::mktime(&tm_val);

    // Find double space separating timezone and message
    size_t msg_pos = line.find("  ", 19);
    std::string msg = (msg_pos != std::string::npos) ? trim(line.substr(msg_pos + 2))
                                                     : trim(line.substr(25));

    UpsEvent ev;
    ev.timestamp = epoch;
    ev.timestamp_str = ts_part;
    ev.message_raw = msg;

    std::string low = msg;
    std::transform(low.begin(), low.end(), low.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (low.find("power failure") != std::string::npos ||
        low.find("running on ups batteries") != std::string::npos) {
      ev.category = EventCategory::PowerFailure;
      ev.message_pt = "Queda de energia — No-break assumiu na bateria (" + msg + ")";
    } else if (low.find("mains returned") != std::string::npos ||
               low.find("power is back") != std::string::npos) {
      ev.category = EventCategory::PowerRestored;
      ev.message_pt = "Energia AC restaurada — Retornou à rede elétrica";
    } else if (low.find("battery") != std::string::npos &&
               (low.find("low") != std::string::npos ||
                low.find("exhausted") != std::string::npos ||
                low.find("replace") != std::string::npos)) {
      ev.category = EventCategory::LowBattery;
      ev.message_pt = "Alerta de bateria: " + msg;
    } else if (low.find("communications with ups lost") != std::string::npos) {
      ev.category = EventCategory::CommLost;
      ev.message_pt = "Comunicação USB com o no-break perdida";
    } else if (low.find("communications with ups restored") != std::string::npos) {
      ev.category = EventCategory::CommRestored;
      ev.message_pt = "Comunicação USB com o no-break restabelecida";
    } else if (low.find("self test") != std::string::npos) {
      ev.category = EventCategory::SelfTest;
      ev.message_pt = "Autoteste do no-break: " + msg;
    } else if (low.find("apcupsd") != std::string::npos) {
      ev.category = EventCategory::Daemon;
      if (low.find("startup succeeded") != std::string::npos) {
        ev.message_pt = "Serviço apcupsd iniciado com sucesso";
      } else if (low.find("shutdown succeeded") != std::string::npos ||
                 low.find("exiting") != std::string::npos) {
        ev.message_pt = "Serviço apcupsd encerrado";
      } else {
        ev.message_pt = msg;
      }
    } else {
      ev.category = EventCategory::Other;
      ev.message_pt = msg;
    }

    events.push_back(std::move(ev));
  }

  // Keep most recent first
  std::reverse(events.begin(), events.end());
  if (events.size() > max_entries) {
    events.resize(max_entries);
  }
  return events;
}

std::string ApcupsdClient::translate_status(const UpsStatus& st) {
  if (!st.connected) return "Desconectado";
  if (st.is_comm_lost()) return "Comunicação Perdida";
  if (st.is_on_battery() && st.is_low_battery()) return "Em Bateria (CRÍTICO)";
  if (st.is_on_battery()) return "Operando na Bateria";
  if (st.is_overload()) return "Sobrecarga!";
  if (st.is_replace_batt()) return "Substituir Bateria";
  if (st.is_online()) {
    if (st.is_charging()) return "Energia AC (Carregando)";
    return "Energia AC (Online)";
  }
  return st.status_raw.empty() ? "Desconhecido" : st.status_raw;
}

std::string ApcupsdClient::translate_last_xfer(const std::string& raw) {
  std::string low = raw;
  std::transform(low.begin(), low.end(), low.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (low.empty() || low.find("no transfers") != std::string::npos) {
    return "Nenhuma transferência registrada";
  }
  if (low.find("self test") != std::string::npos) {
    return "Autoteste automático ou manual";
  }
  if (low.find("low line") != std::string::npos || low.find("brownout") != std::string::npos) {
    return "Subtensão na rede elétrica";
  }
  if (low.find("high line") != std::string::npos) {
    return "Sobretensão na rede elétrica";
  }
  if (low.find("line voltage notch") != std::string::npos ||
      low.find("spike") != std::string::npos) {
    return "Pico ou ruído elétrico na rede";
  }
  if (low.find("blackout") != std::string::npos || low.find("input") != std::string::npos) {
    return "Blecaute / Falta de energia";
  }
  return raw;
}

std::string ApcupsdClient::translate_sense(const std::string& raw) {
  std::string up = to_upper(raw);
  if (up == "HIGH") return "Alta (mais sensível a oscilações)";
  if (up == "MEDIUM") return "Média (padrão recomendado)";
  if (up == "LOW") return "Baixa (tolera mais variações)";
  return raw.empty() ? "—" : raw;
}

std::string ApcupsdClient::translate_self_test(const std::string& raw) {
  std::string up = to_upper(raw);
  if (up == "OK") return "Aprovado (OK)";
  if (up == "NO" || up.empty()) return "Não registrado nesta sessão";
  if (up == "BT") return "Falha — Bateria com baixa capacidade";
  if (up == "NG") return "Falha no autoteste (NG)";
  if (up == "WN") return "Aviso durante autoteste";
  if (up == "IP") return "Autoteste em andamento";
  return raw;
}

std::string ApcupsdClient::field_description_pt(const std::string& key) {
  static const std::map<std::string, std::string> kDesc = {
      {"APC", "Cabeçalho de protocolo apcupsd"},
      {"DATE", "Data e hora da última leitura"},
      {"HOSTNAME", "Nome do computador conectado"},
      {"VERSION", "Versão do daemon apcupsd"},
      {"UPSNAME", "Identificador configurado para o no-break"},
      {"CABLE", "Tipo de cabo de comunicação"},
      {"DRIVER", "Driver de comunicação ativo"},
      {"UPSMODE", "Modo de operação (Stand Alone / Rede)"},
      {"STARTTIME", "Hora em que o apcupsd foi iniciado"},
      {"MODEL", "Modelo reportado pelo firmware do no-break"},
      {"STATUS", "Flags de estado atuais do no-break"},
      {"LINEV", "Tensão elétrica atual na entrada AC"},
      {"OUTPUTV", "Tensão elétrica na saída do no-break"},
      {"LINEFREQ", "Frequência da rede elétrica (Hz)"},
      {"ITEMP", "Temperatura interna do no-break"},
      {"LOADPCT", "Percentual de carga conectada em relação à capacidade"},
      {"BCHARGE", "Nível atual de carga da bateria (%)"},
      {"TIMELEFT", "Autonomia estimada na bateria com a carga atual"},
      {"MBATTCHG", "Percentual mínimo de bateria para desligamento automático"},
      {"MINTIMEL", "Tempo mínimo restante para desligamento automático"},
      {"MAXTIME", "Tempo máximo permitido na bateria (0 = desativado)"},
      {"SENSE", "Sensibilidade a oscilações na rede elétrica"},
      {"LOTRANS", "Tensão mínima de entrada antes de transferir para bateria"},
      {"HITRANS", "Tensão máxima de entrada antes de transferir para bateria"},
      {"ALARMDEL", "Atraso do alarme sonoro ao entrar em bateria"},
      {"BATTV", "Tensão atual medida nos terminais da bateria"},
      {"LASTXFER", "Motivo da última transferência para bateria"},
      {"NUMXFERS", "Número de transferências para bateria nesta sessão"},
      {"TONBATT", "Tempo atual operando na bateria"},
      {"CUMONBATT", "Tempo acumulado na bateria nesta sessão"},
      {"XOFFBATT", "Último momento em que saiu da bateria"},
      {"SELFTEST", "Resultado do último autoteste"},
      {"STATFLAG", "Máscara hexadecimal de flags de status internas"},
      {"SERIALNO", "Número de série reportado pelo firmware"},
      {"BATTDATE", "Data registrada de instalação/troca da bateria"},
      {"NOMINV", "Tensão nominal da rede elétrica"},
      {"NOMBATTV", "Tensão nominal do banco de baterias"},
      {"NOMPOWER", "Potência máxima nominal de saída (Watts)"},
  };
  auto it = kDesc.find(key);
  return it != kDesc.end() ? it->second : "Parâmetro do protocolo apcupsd";
}

std::vector<DiagnosticFinding> ApcupsdClient::analyze_health(
    const UpsStatus& st, const std::vector<UpsEvent>& recent_events) {
  std::vector<DiagnosticFinding> findings;

  if (!st.connected) {
    findings.push_back({DiagnosticSeverity::Critical,
                        "Sem conexão com o serviço apcupsd",
                        st.error_message});
    return findings;
  }

  if (st.is_comm_lost()) {
    findings.push_back(
        {DiagnosticSeverity::Critical,
         "Comunicação USB perdida com o no-break",
         "O daemon apcupsd perdeu contato com o dispositivo USB. Verifique o cabo USB, "
         "tente outra porta USB 2.0 direta na placa-mãe ou verifique se outra VM capturou o USB."});
  }

  if (st.is_on_battery()) {
    findings.push_back(
        {st.is_low_battery() ? DiagnosticSeverity::Critical : DiagnosticSeverity::Warning,
         st.is_low_battery() ? "Bateria em nível CRÍTICO!" : "No-break operando na bateria",
         "A alimentação AC foi interrompida. Salve seus arquivos abertos."});
  }

  if (st.is_replace_batt()) {
    findings.push_back(
        {DiagnosticSeverity::Critical,
         "Firmware solicita substituição da bateria (REPLACEBATT)",
         "O no-break detectou falha no banco de baterias. Recomenda-se substituir as baterias."});
  }

  if (st.is_overload()) {
    findings.push_back(
        {DiagnosticSeverity::Critical,
         "Sobrecarga detectada no no-break",
         "A potência consumida excedeu o limite seguro. Desconecte equipamentos não essenciais."});
  }

  // Runtime below shutdown threshold while fully charged -> classic degraded/uncalibrated battery!
  if (st.is_online() && st.batt_charge_pct >= 95.0 && st.min_time_left_min > 0.0 &&
      st.time_left_min > 0.0 && st.time_left_min < st.min_time_left_min) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1)
        << "Com a bateria em " << st.batt_charge_pct << "% e carga de " << st.load_pct
        << "% (" << std::setprecision(0) << st.load_watts << " W), a autonomia estimada é de apenas "
        << std::setprecision(1) << st.time_left_min
        << " min — abaixo do limite mínimo configurado (" << st.min_time_left_min
        << " min). Se houver queda de energia, o PC pode desligar imediatamente. "
        << "Isso costuma indicar bateria desgastada, com alta resistência interna ou precisando de calibração.";
    findings.push_back({DiagnosticSeverity::Warning,
                        "Tempo de bateria menor que o nível mínimo recomendável",
                        oss.str()});
  }

  // Battery voltage check against nominal
  if (st.nom_batt_v > 0.0 && st.batt_v > 0.0) {
    double ratio = st.batt_v / st.nom_batt_v;
    if (st.is_online() && ratio < 1.03) {
      std::ostringstream oss;
      oss << std::fixed << std::setprecision(1)
          << "Tensão da bateria em " << st.batt_v << " V (nominal " << st.nom_batt_v
          << " V). Em flutuação na rede AC, baterias de chumbo-ácido saudáveis ficam em torno de "
          << (st.nom_batt_v * 1.08) << "–" << (st.nom_batt_v * 1.15)
          << " V. Verifique se a bateria está carregando ou com célula danificada.";
      findings.push_back({DiagnosticSeverity::Warning,
                          "Tensão de bateria abaixo do esperado em flutuação",
                          oss.str()});
    } else if (ratio > 1.22) {
      std::ostringstream oss;
      oss << std::fixed << std::setprecision(1)
          << "Tensão da bateria elevada: " << st.batt_v << " V para banco nominal de "
          << st.nom_batt_v << " V. Verifique o circuito carregador.";
      findings.push_back({DiagnosticSeverity::Warning,
                          "Sobretensão no banco de baterias",
                          oss.str()});
    }
  }

  // High load check
  if (st.load_pct >= 80.0) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(0)
        << "Carga atual em " << st.load_pct << "% (" << st.load_watts << " W de "
        << st.nom_power_w << " W). Operar acima de 80% reduz drasticamente a autonomia e a vida útil.";
    findings.push_back({st.load_pct >= 92.0 ? DiagnosticSeverity::Critical
                                            : DiagnosticSeverity::Warning,
                        "Carga elevada conectada ao no-break",
                        oss.str()});
  }

  // Input line voltage proximity to transfer limits
  if (st.line_v > 0.0 && st.lo_trans_v > 0.0 && st.hi_trans_v > 0.0) {
    if (st.line_v < st.lo_trans_v + 8.0 || st.line_v > st.hi_trans_v - 8.0) {
      std::ostringstream oss;
      oss << std::fixed << std::setprecision(1)
          << "Tensão da rede em " << st.line_v << " V está próxima dos limites de comutação ("
          << st.lo_trans_v << " V – " << st.hi_trans_v << " V).";
      findings.push_back({DiagnosticSeverity::Warning,
                          "Tensão da rede elétrica próxima do limite",
                          oss.str()});
    }
  }

  // Count recent USB comm drops in last 7 days
  std::time_t now = std::time(nullptr);
  int comm_drops_7d = 0;
  for (const auto& ev : recent_events) {
    if (ev.category == EventCategory::CommLost && (now - ev.timestamp) <= 7 * 86400) {
      ++comm_drops_7d;
    }
  }
  if (comm_drops_7d >= 2) {
    std::ostringstream oss;
    oss << "Foram registradas " << comm_drops_7d
        << " perdas de comunicação USB nos últimos 7 dias no log do apcupsd. "
        << "Se isso não foi causado por desconexão manual ou passthrough para VM, "
        << "verifique o cabo USB, portas USB 2.0 traseiras ou gerenciamento de energia USB (autosuspend).";
    findings.push_back({DiagnosticSeverity::Warning,
                        "Quedas recorrentes de comunicação USB",
                        oss.str()});
  }

  if (findings.empty()) {
    findings.push_back(
        {DiagnosticSeverity::Ok,
         "Todos os parâmetros principais estão normais",
         "Rede elétrica estável, carga dentro da faixa segura e comunicação ativa com o no-break."});
  }

  return findings;
}

}  // namespace apc
