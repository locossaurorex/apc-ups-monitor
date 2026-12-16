#pragma once

#include <adwaita.h>
#include <gtk/gtk.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "apcupsd_client.hpp"
#include "chart_widget.hpp"
#include "storage.hpp"
#include "tray_icon.hpp"

namespace apc {

class MainWindow {
 public:
  explicit MainWindow(AdwApplication* app);
  ~MainWindow();

  void present();
  void hide_to_tray();
  void toggle_visible();
  void open_page(const std::string& page_name);
  void request_quit();

 private:
  void load_css();
  void build_ui();
  GtkWidget* build_status_page();
  GtkWidget* build_charts_page();
  GtkWidget* build_events_page();
  GtkWidget* build_energy_page();
  GtkWidget* build_maintenance_page();
  GtkWidget* build_technical_page();

  void schedule_poll();
  void trigger_poll_async();
  static gboolean on_poll_timeout(gpointer user_data);
  static void on_poll_thread(GTask* task, gpointer source_object, gpointer task_data,
                             GCancellable* cancellable);
  static void on_poll_finished(GObject* source_object, GAsyncResult* res,
                               gpointer user_data);

  void apply_poll_result(const UpsStatus& st, const std::vector<UpsEvent>& events);
  void update_status_view();
  void update_charts_view();
  void update_events_view();
  void update_energy_view();
  void update_maintenance_view();
  void update_technical_view();
  void detect_sudden_drops(const UpsStatus& st);
  void maybe_send_notification(const UpsStatus& st);
  void send_anomaly_notification(const AnomalyRecord& rec);
  void set_notifications_enabled(bool enabled, bool show_feedback);
  void sync_notification_controls();

  void show_toast(const std::string& msg);
  std::string build_diagnostic_report() const;

  static void on_sidebar_row_selected(GtkListBox* box, GtkListBoxRow* row,
                                      gpointer user_data);
  static void on_chart_range_changed(GtkDropDown* dd, GParamSpec* pspec,
                                     gpointer user_data);
  static void on_events_filter_changed(GtkDropDown* dd, GParamSpec* pspec,
                                       gpointer user_data);
  static void on_energy_period_changed(GtkDropDown* dd, GParamSpec* pspec,
                                       gpointer user_data);
  static void on_save_energy_settings(GtkButton* btn, gpointer user_data);
  static void on_save_connection_settings(GtkButton* btn, gpointer user_data);
  static void on_copy_report(GtkButton* btn, gpointer user_data);
  static void on_refresh_now(GtkButton* btn, gpointer user_data);
  static void on_mute_toggled(GtkToggleButton* btn, gpointer user_data);
  static void on_notify_switch_changed(GObject* obj, GParamSpec* pspec, gpointer user_data);
  static void on_open_apctest_terminal(GtkButton* btn, gpointer user_data);
  static void on_clear_anomalies(GtkButton* btn, gpointer user_data);
  static gboolean on_close_request(GtkWindow* win, gpointer user_data);

  static bool is_autostart_enabled();
  static bool set_autostart_enabled(bool enable);

  AdwApplication* app_ = nullptr;
  AdwApplicationWindow* window_ = nullptr;
  AdwToastOverlay* toast_overlay_ = nullptr;
  AdwNavigationSplitView* split_view_ = nullptr;
  AdwNavigationPage* content_page_ = nullptr;
  AdwBanner* alert_banner_ = nullptr;
  GtkStack* stack_ = nullptr;
  GtkListBox* sidebar_list_ = nullptr;
  GtkLabel* header_subtitle_ = nullptr;
  GtkToggleButton* mute_btn_ = nullptr;
  bool syncing_notify_ui_ = false;

  ApcupsdClient client_;
  Storage storage_;
  AppSettings settings_;
  std::unique_ptr<TrayIcon> tray_;
  bool force_quit_ = false;

  UpsStatus last_status_;
  UpsStatus prev_connected_status_;
  bool has_prev_connected_ = false;
  std::vector<UpsEvent> last_events_;
  std::vector<AnomalyRecord> last_anomalies_;
  std::map<std::string, std::time_t> anomaly_last_notif_;
  std::string prev_power_state_;
  bool poll_in_flight_ = false;
  guint poll_timer_id_ = 0;

  // --- Status page widgets ---
  GtkLabel* kpi_source_val_ = nullptr;
  GtkLabel* kpi_source_sub_ = nullptr;
  GtkLabel* kpi_batt_val_ = nullptr;
  GtkLabel* kpi_batt_sub_ = nullptr;
  GtkLabel* kpi_runtime_val_ = nullptr;
  GtkLabel* kpi_runtime_sub_ = nullptr;
  GtkLabel* kpi_load_val_ = nullptr;
  GtkLabel* kpi_load_sub_ = nullptr;

  GtkProgressBar* load_bar_ = nullptr;
  GtkLabel* load_bar_caption_ = nullptr;

  AdwActionRow* row_line_v_ = nullptr;
  AdwActionRow* row_batt_v_ = nullptr;
  AdwActionRow* row_energy_rate_ = nullptr;
  AdwActionRow* row_last_xfer_ = nullptr;
  AdwActionRow* row_selftest_ = nullptr;
  AdwActionRow* row_xfers_count_ = nullptr;
  AdwActionRow* row_extra_sensors_ = nullptr;
  GtkBox* status_diag_box_ = nullptr;

  // --- Charts page widgets ---
  GtkDropDown* chart_range_dd_ = nullptr;
  std::unique_ptr<ChartWidget> chart_voltage_;
  std::unique_ptr<ChartWidget> chart_watts_;
  std::unique_ptr<ChartWidget> chart_batt_pct_;
  std::unique_ptr<ChartWidget> chart_batt_v_;

  // --- Events page widgets ---
  GtkDropDown* events_period_dd_ = nullptr;
  GtkLabel* ev_power_fail_lbl_ = nullptr;
  GtkLabel* ev_comm_lost_lbl_ = nullptr;
  GtkLabel* ev_selftest_lbl_ = nullptr;
  GtkLabel* ev_onbatt_time_lbl_ = nullptr;
  GtkListBox* anomalies_listbox_ = nullptr;
  GtkListBox* events_listbox_ = nullptr;

  // --- Energy page widgets ---
  GtkDropDown* energy_period_dd_ = nullptr;
  GtkLabel* en_kwh_val_ = nullptr;
  GtkLabel* en_cost_val_ = nullptr;
  GtkLabel* en_co2_val_ = nullptr;
  GtkLabel* en_avg_w_val_ = nullptr;
  AdwActionRow* en_proj_month_row_ = nullptr;
  AdwActionRow* en_equiv_lamp_row_ = nullptr;
  AdwActionRow* en_equiv_car_row_ = nullptr;
  AdwActionRow* en_tracked_row_ = nullptr;
  AdwSpinRow* spin_kwh_cost_ = nullptr;
  AdwSpinRow* spin_co2_factor_ = nullptr;

  // --- Maintenance & Diagnostics page widgets ---
  GtkBox* maint_diag_box_ = nullptr;
  AdwActionRow* m_sense_row_ = nullptr;
  AdwActionRow* m_voltage_window_row_ = nullptr;
  AdwActionRow* m_alarm_row_ = nullptr;
  AdwActionRow* m_shutdown_row_ = nullptr;
  AdwActionRow* m_battdate_row_ = nullptr;

  // --- Technical & Config page widgets ---
  GtkListBox* tech_listbox_ = nullptr;
  AdwEntryRow* entry_host_ = nullptr;
  AdwSpinRow* spin_port_ = nullptr;
  AdwSpinRow* spin_poll_ = nullptr;
  AdwSwitchRow* switch_notify_ = nullptr;
  AdwSwitchRow* switch_close_tray_ = nullptr;
  AdwSwitchRow* switch_autostart_ = nullptr;
  AdwSwitchRow* switch_drop_detector_ = nullptr;
  AdwSpinRow* spin_line_v_drop_ = nullptr;
  AdwSpinRow* spin_batt_v_drop_ = nullptr;
  AdwActionRow* db_path_row_ = nullptr;
};

}  // namespace apc
