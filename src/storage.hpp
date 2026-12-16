#pragma once

#include <sqlite3.h>

#include <ctime>
#include <string>
#include <vector>

#include "apcupsd_client.hpp"

namespace apc {

struct SamplePoint {
  std::time_t timestamp = 0;
  double line_v = 0.0;
  double load_pct = 0.0;
  double load_watts = 0.0;
  double batt_charge = 0.0;
  double batt_v = 0.0;
  double time_left_min = 0.0;
};

struct EnergySummary {
  double total_kwh = 0.0;
  double total_cost = 0.0;
  double total_co2_grams = 0.0;
  double avg_watts = 0.0;
  double peak_watts = 0.0;
  double tracked_hours = 0.0;
  int sample_count = 0;
};

struct AnomalyRecord {
  int64_t id = 0;
  std::time_t timestamp = 0;
  std::string kind;      // LINEV_DROP, LINEV_SPIKE, BATTV_DROP, LOAD_ANOMALY, POWER_EVENT, UNEXPECTED_REBOOT
  std::string severity;  // warn, critical
  std::string title;
  std::string detail;
  double line_v = 0.0;
  double load_watts = 0.0;
  double batt_v = 0.0;
  double batt_charge = 0.0;
  double time_left_min = 0.0;
};

struct AppSettings {
  std::string host = "127.0.0.1";
  int port = 3551;
  int poll_interval_sec = 1;        // 1s para capturar quedas bruscas com precisão
  double kwh_cost_brl = 0.85;       // Tarifa média no Brasil (editável)
  double co2_grams_per_kwh = 70.0;  // Matriz elétrica brasileira ~70 g CO2/kWh
  bool notifications_enabled = true;
  bool close_to_tray = true;
  bool drop_detector_enabled = true;
  double line_v_drop_threshold = 5.0;  // Queda súbita >= 5 V na rede AC
  double batt_v_drop_threshold = 0.4;  // Queda súbita >= 0,4 V na bateria
};

class Storage {
 public:
  Storage();
  ~Storage();

  Storage(const Storage&) = delete;
  Storage& operator=(const Storage&) = delete;

  bool open_default();
  bool is_open() const { return db_ != nullptr; }
  const std::string& db_path() const { return db_path_; }

  void record_sample(const UpsStatus& st);
  std::vector<SamplePoint> get_samples_since(std::time_t since_epoch,
                                             int max_points = 360) const;
  bool get_latest_sample(SamplePoint& out) const;
  EnergySummary compute_energy_since(std::time_t since_epoch,
                                     double kwh_cost_brl,
                                     double co2_grams_per_kwh) const;

  void record_anomaly(const AnomalyRecord& rec);
  std::vector<AnomalyRecord> get_anomalies_since(std::time_t since_epoch,
                                                 int limit = 150) const;
  void clear_anomalies();

  void mark_session_started();
  void mark_clean_shutdown();
  bool check_and_log_unexpected_reboot();

  AppSettings load_settings() const;
  void save_settings(const AppSettings& s);

  void prune_old_samples(int keep_days = 60);

 private:
  void init_schema();
  std::string get_kv(const std::string& key, const std::string& fallback) const;
  void set_kv(const std::string& key, const std::string& value);

  sqlite3* db_ = nullptr;
  std::string db_path_;
  std::time_t last_sample_time_ = 0;
};

}  // namespace apc
