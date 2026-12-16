#include "storage.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace apc {

Storage::Storage() = default;

Storage::~Storage() {
  if (db_) {
    sqlite3_close(db_);
    db_ = nullptr;
  }
}

bool Storage::open_default() {
  std::filesystem::path base;
  if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
    base = xdg;
  } else if (const char* home = std::getenv("HOME"); home && *home) {
    base = std::filesystem::path(home) / ".local" / "share";
  } else {
    base = "/tmp";
  }

  std::filesystem::path dir = base / "apc-ups-monitor";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);

  db_path_ = (dir / "history.db").string();
  if (sqlite3_open(db_path_.c_str(), &db_) != SQLITE_OK) {
    if (db_) {
      sqlite3_close(db_);
      db_ = nullptr;
    }
    return false;
  }

  sqlite3_busy_timeout(db_, 2000);
  init_schema();
  prune_old_samples(60);
  return true;
}

void Storage::init_schema() {
  if (!db_) return;
  const char* sql = R"SQL(
    PRAGMA journal_mode=WAL;
    PRAGMA synchronous=NORMAL;
    CREATE TABLE IF NOT EXISTS samples (
      ts INTEGER NOT NULL,
      line_v REAL NOT NULL,
      load_pct REAL NOT NULL,
      load_watts REAL NOT NULL,
      batt_charge REAL NOT NULL,
      batt_v REAL NOT NULL,
      time_left_min REAL NOT NULL,
      status TEXT NOT NULL
    );
    CREATE INDEX IF NOT EXISTS idx_samples_ts ON samples(ts);

    CREATE TABLE IF NOT EXISTS anomalies (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      ts INTEGER NOT NULL,
      kind TEXT NOT NULL,
      severity TEXT NOT NULL,
      title TEXT NOT NULL,
      detail TEXT NOT NULL,
      line_v REAL NOT NULL,
      load_watts REAL NOT NULL,
      batt_v REAL NOT NULL,
      batt_charge REAL NOT NULL,
      time_left_min REAL NOT NULL
    );
    CREATE INDEX IF NOT EXISTS idx_anomalies_ts ON anomalies(ts);

    CREATE TABLE IF NOT EXISTS settings (
      key TEXT PRIMARY KEY,
      value TEXT NOT NULL
    );
  )SQL";
  sqlite3_exec(db_, sql, nullptr, nullptr, nullptr);
}

void Storage::record_sample(const UpsStatus& st) {
  if (!db_ || !st.connected) return;
  std::time_t now = std::time(nullptr);
  // Avoid writing duplicate samples within the same second
  if (now <= last_sample_time_) return;
  last_sample_time_ = now;

  const char* sql =
      "INSERT INTO samples (ts, line_v, load_pct, load_watts, batt_charge, batt_v, "
      "time_left_min, status) VALUES (?, ?, ?, ?, ?, ?, ?, ?);";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return;

  sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(now));
  sqlite3_bind_double(stmt, 2, st.line_v);
  sqlite3_bind_double(stmt, 3, st.load_pct);
  sqlite3_bind_double(stmt, 4, st.load_watts);
  sqlite3_bind_double(stmt, 5, st.batt_charge_pct);
  sqlite3_bind_double(stmt, 6, st.batt_v);
  sqlite3_bind_double(stmt, 7, st.time_left_min);
  sqlite3_bind_text(stmt, 8, st.status_raw.c_str(), -1, SQLITE_TRANSIENT);

  sqlite3_step(stmt);
  sqlite3_finalize(stmt);
}

std::vector<SamplePoint> Storage::get_samples_since(std::time_t since_epoch,
                                                    int max_points) const {
  std::vector<SamplePoint> raw;
  if (!db_) return raw;

  const char* sql =
      "SELECT ts, line_v, load_pct, load_watts, batt_charge, batt_v, time_left_min "
      "FROM samples WHERE ts >= ? ORDER BY ts ASC;";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return raw;

  sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(since_epoch));
  while (sqlite3_step(stmt) == SQLITE_ROW) {
    SamplePoint pt;
    pt.timestamp = static_cast<std::time_t>(sqlite3_column_int64(stmt, 0));
    pt.line_v = sqlite3_column_double(stmt, 1);
    pt.load_pct = sqlite3_column_double(stmt, 2);
    pt.load_watts = sqlite3_column_double(stmt, 3);
    pt.batt_charge = sqlite3_column_double(stmt, 4);
    pt.batt_v = sqlite3_column_double(stmt, 5);
    pt.time_left_min = sqlite3_column_double(stmt, 6);
    raw.push_back(pt);
  }
  sqlite3_finalize(stmt);

  if (max_points <= 0 || static_cast<int>(raw.size()) <= max_points) {
    return raw;
  }

  // Uniform downsampling keeping first and last point
  std::vector<SamplePoint> sampled;
  sampled.reserve(static_cast<size_t>(max_points));
  double step = static_cast<double>(raw.size() - 1) / static_cast<double>(max_points - 1);
  for (int i = 0; i < max_points; ++i) {
    size_t idx = static_cast<size_t>(i * step);
    if (idx >= raw.size()) idx = raw.size() - 1;
    sampled.push_back(raw[idx]);
  }
  return sampled;
}

bool Storage::get_latest_sample(SamplePoint& out) const {
  if (!db_) return false;
  const char* sql =
      "SELECT ts, line_v, load_pct, load_watts, batt_charge, batt_v, time_left_min "
      "FROM samples ORDER BY ts DESC LIMIT 1;";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
  bool found = false;
  if (sqlite3_step(stmt) == SQLITE_ROW) {
    out.timestamp = static_cast<std::time_t>(sqlite3_column_int64(stmt, 0));
    out.line_v = sqlite3_column_double(stmt, 1);
    out.load_pct = sqlite3_column_double(stmt, 2);
    out.load_watts = sqlite3_column_double(stmt, 3);
    out.batt_charge = sqlite3_column_double(stmt, 4);
    out.batt_v = sqlite3_column_double(stmt, 5);
    out.time_left_min = sqlite3_column_double(stmt, 6);
    found = true;
  }
  sqlite3_finalize(stmt);
  return found;
}

void Storage::record_anomaly(const AnomalyRecord& rec) {
  if (!db_) return;
  const char* sql =
      "INSERT INTO anomalies (ts, kind, severity, title, detail, line_v, load_watts, "
      "batt_v, batt_charge, time_left_min) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return;

  std::time_t ts = rec.timestamp > 0 ? rec.timestamp : std::time(nullptr);
  sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(ts));
  sqlite3_bind_text(stmt, 2, rec.kind.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt, 3, rec.severity.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt, 4, rec.title.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt, 5, rec.detail.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_double(stmt, 6, rec.line_v);
  sqlite3_bind_double(stmt, 7, rec.load_watts);
  sqlite3_bind_double(stmt, 8, rec.batt_v);
  sqlite3_bind_double(stmt, 9, rec.batt_charge);
  sqlite3_bind_double(stmt, 10, rec.time_left_min);

  sqlite3_step(stmt);
  sqlite3_finalize(stmt);

  // Flush WAL immediately so even an instant power cut preserves the anomaly
  sqlite3_wal_checkpoint_v2(db_, nullptr, SQLITE_CHECKPOINT_PASSIVE, nullptr, nullptr);
}

std::vector<AnomalyRecord> Storage::get_anomalies_since(std::time_t since_epoch,
                                                        int limit) const {
  std::vector<AnomalyRecord> out;
  if (!db_) return out;

  const char* sql =
      "SELECT id, ts, kind, severity, title, detail, line_v, load_watts, batt_v, "
      "batt_charge, time_left_min FROM anomalies WHERE ts >= ? ORDER BY ts DESC LIMIT ?;";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return out;

  sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(since_epoch));
  sqlite3_bind_int(stmt, 2, limit);

  while (sqlite3_step(stmt) == SQLITE_ROW) {
    AnomalyRecord r;
    r.id = sqlite3_column_int64(stmt, 0);
    r.timestamp = static_cast<std::time_t>(sqlite3_column_int64(stmt, 1));
    if (const auto* t = sqlite3_column_text(stmt, 2)) r.kind = reinterpret_cast<const char*>(t);
    if (const auto* t = sqlite3_column_text(stmt, 3)) r.severity = reinterpret_cast<const char*>(t);
    if (const auto* t = sqlite3_column_text(stmt, 4)) r.title = reinterpret_cast<const char*>(t);
    if (const auto* t = sqlite3_column_text(stmt, 5)) r.detail = reinterpret_cast<const char*>(t);
    r.line_v = sqlite3_column_double(stmt, 6);
    r.load_watts = sqlite3_column_double(stmt, 7);
    r.batt_v = sqlite3_column_double(stmt, 8);
    r.batt_charge = sqlite3_column_double(stmt, 9);
    r.time_left_min = sqlite3_column_double(stmt, 10);
    out.push_back(std::move(r));
  }
  sqlite3_finalize(stmt);
  return out;
}

void Storage::clear_anomalies() {
  if (!db_) return;
  sqlite3_exec(db_, "DELETE FROM anomalies;", nullptr, nullptr, nullptr);
}

void Storage::mark_session_started() {
  set_kv("clean_shutdown", "0");
}

void Storage::mark_clean_shutdown() {
  set_kv("clean_shutdown", "1");
  if (db_) {
    sqlite3_wal_checkpoint_v2(db_, nullptr, SQLITE_CHECKPOINT_PASSIVE, nullptr, nullptr);
  }
}

bool Storage::check_and_log_unexpected_reboot() {
  if (!db_) return false;
  std::string clean = get_kv("clean_shutdown", "1");
  if (clean != "0") return false;

  SamplePoint last;
  if (!get_latest_sample(last)) return false;

  std::time_t now = std::time(nullptr);
  // Only flag if there was at least a 5-second gap since last reading
  if (now - last.timestamp < 5) return false;

  std::tm tm_val {};
  localtime_r(&last.timestamp, &tm_val);
  char ts_buf[32];
  std::strftime(ts_buf, sizeof(ts_buf), "%Y-%m-%d %H:%M:%S", &tm_val);

  std::ostringstream oss;
  oss << std::fixed << std::setprecision(1)
      << "O monitor não foi encerrado normalmente (possível reinício súbito/queda de energia). "
      << "Última leitura gravada em " << ts_buf << ": Rede " << last.line_v
      << " V • Carga " << std::setprecision(0) << last.load_watts << " W ("
      << last.load_pct << "%) • Bateria " << last.batt_charge << "% ("
      << std::setprecision(1) << last.batt_v << " V, autonomia " << last.time_left_min
      << " min).";

  AnomalyRecord rec;
  rec.timestamp = last.timestamp;
  rec.kind = "UNEXPECTED_REBOOT";
  rec.severity = "critical";
  rec.title = "Possível reinício inesperado / queda abrupta detectada (Caixa-Preta)";
  rec.detail = oss.str();
  rec.line_v = last.line_v;
  rec.load_watts = last.load_watts;
  rec.batt_v = last.batt_v;
  rec.batt_charge = last.batt_charge;
  rec.time_left_min = last.time_left_min;
  record_anomaly(rec);
  return true;
}

EnergySummary Storage::compute_energy_since(std::time_t since_epoch,
                                            double kwh_cost_brl,
                                            double co2_grams_per_kwh) const {
  EnergySummary sum;
  if (!db_) return sum;

  const char* sql =
      "SELECT ts, load_watts FROM samples WHERE ts >= ? ORDER BY ts ASC;";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return sum;

  sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(since_epoch));

  bool has_prev = false;
  std::time_t prev_ts = 0;
  double prev_w = 0.0;
  double sum_w = 0.0;
  double total_wh = 0.0;
  double total_sec = 0.0;

  while (sqlite3_step(stmt) == SQLITE_ROW) {
    std::time_t ts = static_cast<std::time_t>(sqlite3_column_int64(stmt, 0));
    double w = sqlite3_column_double(stmt, 1);
    ++sum.sample_count;
    sum_w += w;
    sum.peak_watts = std::max(sum.peak_watts, w);

    if (has_prev) {
      double dt = static_cast<double>(ts - prev_ts);
      // Ignore long gaps (e.g. PC was powered off > 15 min)
      if (dt > 0.0 && dt <= 900.0) {
        double avg_seg_w = 0.5 * (prev_w + w);
        total_wh += avg_seg_w * (dt / 3600.0);
        total_sec += dt;
      }
    }
    prev_ts = ts;
    prev_w = w;
    has_prev = true;
  }
  sqlite3_finalize(stmt);

  if (sum.sample_count > 0) {
    sum.avg_watts = sum_w / static_cast<double>(sum.sample_count);
  }
  sum.tracked_hours = total_sec / 3600.0;
  sum.total_kwh = total_wh / 1000.0;
  sum.total_cost = sum.total_kwh * kwh_cost_brl;
  sum.total_co2_grams = sum.total_kwh * co2_grams_per_kwh;
  return sum;
}

std::string Storage::get_kv(const std::string& key, const std::string& fallback) const {
  if (!db_) return fallback;
  const char* sql = "SELECT value FROM settings WHERE key = ?;";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return fallback;
  sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
  std::string out = fallback;
  if (sqlite3_step(stmt) == SQLITE_ROW) {
    const unsigned char* txt = sqlite3_column_text(stmt, 0);
    if (txt) out = reinterpret_cast<const char*>(txt);
  }
  sqlite3_finalize(stmt);
  return out;
}

void Storage::set_kv(const std::string& key, const std::string& value) {
  if (!db_) return;
  const char* sql =
      "INSERT INTO settings (key, value) VALUES (?, ?) "
      "ON CONFLICT(key) DO UPDATE SET value = excluded.value;";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return;
  sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt, 2, value.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_step(stmt);
  sqlite3_finalize(stmt);
}

AppSettings Storage::load_settings() const {
  AppSettings s;
  s.host = get_kv("host", s.host);
  try {
    s.port = std::stoi(get_kv("port", std::to_string(s.port)));
    s.poll_interval_sec =
        std::clamp(std::stoi(get_kv("poll_interval_sec", std::to_string(s.poll_interval_sec))),
                   1, 60);
    s.kwh_cost_brl = std::stod(get_kv("kwh_cost_brl", std::to_string(s.kwh_cost_brl)));
    s.co2_grams_per_kwh =
        std::stod(get_kv("co2_grams_per_kwh", std::to_string(s.co2_grams_per_kwh)));
    s.notifications_enabled = (get_kv("notifications_enabled", "1") != "0");
    s.close_to_tray = (get_kv("close_to_tray", "1") != "0");
    s.drop_detector_enabled = (get_kv("drop_detector_enabled", "1") != "0");
    s.line_v_drop_threshold =
        std::clamp(std::stod(get_kv("line_v_drop_threshold",
                                    std::to_string(s.line_v_drop_threshold))),
                   1.0, 40.0);
    s.batt_v_drop_threshold =
        std::clamp(std::stod(get_kv("batt_v_drop_threshold",
                                    std::to_string(s.batt_v_drop_threshold))),
                   0.1, 5.0);
  } catch (...) {
  }
  return s;
}

void Storage::save_settings(const AppSettings& s) {
  set_kv("host", s.host);
  set_kv("port", std::to_string(s.port));
  set_kv("poll_interval_sec", std::to_string(s.poll_interval_sec));
  set_kv("kwh_cost_brl", std::to_string(s.kwh_cost_brl));
  set_kv("co2_grams_per_kwh", std::to_string(s.co2_grams_per_kwh));
  set_kv("notifications_enabled", s.notifications_enabled ? "1" : "0");
  set_kv("close_to_tray", s.close_to_tray ? "1" : "0");
  set_kv("drop_detector_enabled", s.drop_detector_enabled ? "1" : "0");
  set_kv("line_v_drop_threshold", std::to_string(s.line_v_drop_threshold));
  set_kv("batt_v_drop_threshold", std::to_string(s.batt_v_drop_threshold));
}

void Storage::prune_old_samples(int keep_days) {
  if (!db_) return;
  std::time_t cutoff = std::time(nullptr) - static_cast<std::time_t>(keep_days) * 86400;
  const char* sql = "DELETE FROM samples WHERE ts < ?;";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return;
  sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(cutoff));
  sqlite3_step(stmt);
  sqlite3_finalize(stmt);
}

}  // namespace apc
