#pragma once

#include <ctime>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace apc {

struct UpsStatus {
  bool connected = false;
  std::string error_message;

  // Identity & daemon
  std::string ups_name;
  std::string model;
  std::string serial_no;
  std::string driver;
  std::string cable;
  std::string version;
  std::string hostname;
  std::string start_time;
  std::string apc_date;
  std::string batt_date;

  // State
  std::string status_raw;
  std::string last_xfer_raw;
  std::string self_test_raw;
  std::string sense_raw;
  std::string alarm_del_raw;
  std::string stat_flag;
  std::string xoff_batt;

  // Numeric metrics
  double line_v = 0.0;
  double output_v = 0.0;
  bool has_output_v = false;
  double line_freq = 0.0;
  bool has_line_freq = false;
  double internal_temp = 0.0;
  bool has_internal_temp = false;

  double load_pct = 0.0;
  double nom_power_w = 0.0;
  double load_watts = 0.0;

  double batt_charge_pct = 0.0;
  double time_left_min = 0.0;
  double batt_v = 0.0;
  double nom_batt_v = 0.0;

  double nom_in_v = 0.0;
  double lo_trans_v = 0.0;
  double hi_trans_v = 0.0;

  double min_batt_chg_pct = 0.0;
  double min_time_left_min = 0.0;
  int max_time_sec = 0;

  int num_xfers = 0;
  int ton_batt_sec = 0;
  int cum_on_batt_sec = 0;

  // Raw ordered fields for technical view
  std::vector<std::pair<std::string, std::string>> raw_fields;

  // Convenience helpers
  bool is_online() const;
  bool is_on_battery() const;
  bool is_low_battery() const;
  bool is_overload() const;
  bool is_replace_batt() const;
  bool is_comm_lost() const;
  bool is_charging() const;
};

enum class EventCategory {
  PowerFailure,
  PowerRestored,
  LowBattery,
  CommLost,
  CommRestored,
  SelfTest,
  Daemon,
  Other
};

struct UpsEvent {
  std::time_t timestamp = 0;
  std::string timestamp_str;
  EventCategory category = EventCategory::Other;
  std::string message_raw;
  std::string message_pt;
};

enum class DiagnosticSeverity {
  Ok,
  Warning,
  Critical
};

struct DiagnosticFinding {
  DiagnosticSeverity severity = DiagnosticSeverity::Ok;
  std::string title;
  std::string detail;
};

class ApcupsdClient {
 public:
  ApcupsdClient(std::string host = "127.0.0.1", int port = 3551);

  void set_endpoint(const std::string& host, int port);
  const std::string& host() const { return host_; }
  int port() const { return port_; }

  UpsStatus query_status() const;
  std::vector<UpsEvent> read_events_file(
      const std::string& path = "/var/log/apcupsd.events",
      size_t max_entries = 500) const;

  static std::string translate_status(const UpsStatus& st);
  static std::string translate_last_xfer(const std::string& raw);
  static std::string translate_sense(const std::string& raw);
  static std::string translate_self_test(const std::string& raw);
  static std::string field_description_pt(const std::string& key);
  static std::vector<DiagnosticFinding> analyze_health(
      const UpsStatus& st, const std::vector<UpsEvent>& recent_events);

 private:
  std::string host_;
  int port_;
};

}  // namespace apc
