#include "main_window.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace apc {

namespace {

struct PollPayload {
  std::string host;
  int port = 3551;
  UpsStatus status;
  std::vector<UpsEvent> events;
};

std::string fmt_double(double v, int decimals = 1) {
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(decimals) << v;
  std::string s = oss.str();
  std::replace(s.begin(), s.end(), '.', ',');
  return s;
}

std::string fmt_duration_sec(int sec) {
  if (sec <= 0) return "0 s";
  int h = sec / 3600;
  int m = (sec % 3600) / 60;
  int s = sec % 60;
  std::ostringstream oss;
  if (h > 0) oss << h << " h ";
  if (m > 0 || h > 0) oss << m << " min ";
  oss << s << " s";
  return oss.str();
}

void clear_box_children(GtkBox* box) {
  while (GtkWidget* child = gtk_widget_get_first_child(GTK_WIDGET(box))) {
    gtk_box_remove(box, child);
  }
}

void clear_listbox_rows(GtkListBox* box) {
  while (GtkWidget* child = gtk_widget_get_first_child(GTK_WIDGET(box))) {
    gtk_list_box_remove(box, child);
  }
}

void set_status_color_class(GtkWidget* w, const char* cls) {
  gtk_widget_remove_css_class(w, "status-ok");
  gtk_widget_remove_css_class(w, "status-warn");
  gtk_widget_remove_css_class(w, "status-danger");
  gtk_widget_remove_css_class(w, "status-accent");
  if (cls && *cls) {
    gtk_widget_add_css_class(w, cls);
  }
}

GtkWidget* make_kpi_card(const char* icon_name, const char* title, GtkLabel** out_val,
                         GtkLabel** out_sub) {
  GtkWidget* card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_add_css_class(card, "kpi-card");
  gtk_widget_set_hexpand(card, TRUE);

  GtkWidget* top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  GtkWidget* icon = gtk_image_new_from_icon_name(icon_name);
  gtk_image_set_pixel_size(GTK_IMAGE(icon), 18);
  gtk_widget_add_css_class(icon, "dim-label");

  GtkWidget* lbl_title = gtk_label_new(title);
  gtk_widget_add_css_class(lbl_title, "kpi-title");
  gtk_widget_set_halign(lbl_title, GTK_ALIGN_START);

  gtk_box_append(GTK_BOX(top), icon);
  gtk_box_append(GTK_BOX(top), lbl_title);

  GtkWidget* lbl_val = gtk_label_new("—");
  gtk_widget_add_css_class(lbl_val, "kpi-value");
  gtk_widget_set_halign(lbl_val, GTK_ALIGN_START);

  GtkWidget* lbl_sub = gtk_label_new(" ");
  gtk_widget_add_css_class(lbl_sub, "kpi-subtitle");
  gtk_widget_set_halign(lbl_sub, GTK_ALIGN_START);
  gtk_label_set_ellipsize(GTK_LABEL(lbl_sub), PANGO_ELLIPSIZE_END);

  gtk_box_append(GTK_BOX(card), top);
  gtk_box_append(GTK_BOX(card), lbl_val);
  gtk_box_append(GTK_BOX(card), lbl_sub);

  *out_val = GTK_LABEL(lbl_val);
  *out_sub = GTK_LABEL(lbl_sub);
  return card;
}

GtkWidget* make_sidebar_row(const char* page_name, const char* title,
                            const char* icon_name) {
  GtkWidget* row = gtk_list_box_row_new();
  g_object_set_data_full(G_OBJECT(row), "page-name", g_strdup(page_name), g_free);
  g_object_set_data_full(G_OBJECT(row), "page-title", g_strdup(title), g_free);

  GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_set_margin_top(box, 6);
  gtk_widget_set_margin_bottom(box, 6);
  gtk_widget_set_margin_start(box, 6);
  gtk_widget_set_margin_end(box, 6);

  GtkWidget* icon = gtk_image_new_from_icon_name(icon_name);
  gtk_image_set_pixel_size(GTK_IMAGE(icon), 18);

  GtkWidget* label = gtk_label_new(title);
  gtk_widget_set_halign(label, GTK_ALIGN_START);

  gtk_box_append(GTK_BOX(box), icon);
  gtk_box_append(GTK_BOX(box), label);
  gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
  return row;
}

void populate_diagnostics_box(GtkBox* box, const std::vector<DiagnosticFinding>& findings) {
  clear_box_children(box);
  for (const auto& f : findings) {
    GtkWidget* card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    const char* icon_name = "emblem-ok-symbolic";
    if (f.severity == DiagnosticSeverity::Critical) {
      gtk_widget_add_css_class(card, "diagnostic-box-danger");
      icon_name = "dialog-error-symbolic";
    } else if (f.severity == DiagnosticSeverity::Warning) {
      gtk_widget_add_css_class(card, "diagnostic-box");
      icon_name = "dialog-warning-symbolic";
    } else {
      gtk_widget_add_css_class(card, "diagnostic-box-ok");
    }

    GtkWidget* icon = gtk_image_new_from_icon_name(icon_name);
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 24);
    gtk_widget_set_valign(icon, GTK_ALIGN_START);
    gtk_widget_set_margin_top(icon, 2);

    GtkWidget* text_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_hexpand(text_box, TRUE);

    GtkWidget* t = gtk_label_new(f.title.c_str());
    gtk_widget_add_css_class(t, "heading");
    gtk_widget_set_halign(t, GTK_ALIGN_START);
    gtk_label_set_wrap(GTK_LABEL(t), TRUE);

    GtkWidget* d = gtk_label_new(f.detail.c_str());
    gtk_widget_set_halign(d, GTK_ALIGN_START);
    gtk_label_set_wrap(GTK_LABEL(d), TRUE);
    gtk_label_set_xalign(GTK_LABEL(d), 0.0f);

    gtk_box_append(GTK_BOX(text_box), t);
    gtk_box_append(GTK_BOX(text_box), d);

    gtk_box_append(GTK_BOX(card), icon);
    gtk_box_append(GTK_BOX(card), text_box);
    gtk_box_append(box, card);
  }
}

}  // namespace

MainWindow::MainWindow(AdwApplication* app) : app_(app) {
  storage_.open_default();
  settings_ = storage_.load_settings();
  client_.set_endpoint(settings_.host, settings_.port);

  // Black-box check: detect if previous session ended abruptly (hard reboot / power cut)
  bool detected_crash = storage_.check_and_log_unexpected_reboot();
  storage_.mark_session_started();

  load_css();
  build_ui();

  // Start native StatusNotifierItem tray icon (ZorinOS / GNOME AppIndicator)
  TrayCallbacks cb;
  cb.on_toggle_window = [this]() { toggle_visible(); };
  cb.on_open_page = [this](const std::string& page) { open_page(page); };
  cb.on_refresh = [this]() { trigger_poll_async(); };
  cb.on_toggle_mute = [this]() {
    set_notifications_enabled(!settings_.notifications_enabled, true);
  };
  cb.on_quit = [this]() { request_quit(); };
  tray_ = std::make_unique<TrayIcon>(std::move(cb));
  tray_->set_notifications_muted(!settings_.notifications_enabled);
  tray_->start();

  if (detected_crash && settings_.notifications_enabled) {
    GNotification* notif =
        g_notification_new("⚠ Caixa-Preta APC: Reinício Abrupto Detectado");
    g_notification_set_body(
        notif,
        "A última leitura antes da queda foi salva em Performance e Eventos.");
    g_notification_set_priority(notif, G_NOTIFICATION_PRIORITY_HIGH);
    g_application_send_notification(G_APPLICATION(app_), "ups-blackbox-crash", notif);
    g_object_unref(notif);
  }

  trigger_poll_async();
  schedule_poll();
}

MainWindow::~MainWindow() {
  storage_.mark_clean_shutdown();
  if (tray_) {
    tray_->stop();
    tray_.reset();
  }
  if (poll_timer_id_ != 0) {
    g_source_remove(poll_timer_id_);
    poll_timer_id_ = 0;
  }
}

void MainWindow::present() {
  gtk_widget_set_visible(GTK_WIDGET(window_), TRUE);
  gtk_window_present(GTK_WINDOW(window_));
}

void MainWindow::hide_to_tray() {
  gtk_widget_set_visible(GTK_WIDGET(window_), FALSE);
}

void MainWindow::toggle_visible() {
  if (gtk_widget_get_visible(GTK_WIDGET(window_))) {
    hide_to_tray();
  } else {
    present();
  }
}

void MainWindow::open_page(const std::string& page_name) {
  if (sidebar_list_) {
    for (int i = 0;; ++i) {
      GtkListBoxRow* row = gtk_list_box_get_row_at_index(sidebar_list_, i);
      if (!row) break;
      const char* name =
          static_cast<const char*>(g_object_get_data(G_OBJECT(row), "page-name"));
      if (name && page_name == name) {
        gtk_list_box_select_row(sidebar_list_, row);
        break;
      }
    }
  }
  present();
}

void MainWindow::request_quit() {
  force_quit_ = true;
  storage_.mark_clean_shutdown();
  if (tray_) tray_->stop();
  g_application_quit(G_APPLICATION(app_));
}

gboolean MainWindow::on_close_request(GtkWindow* /*win*/, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  if (self->settings_.close_to_tray && !self->force_quit_) {
    self->hide_to_tray();
    return TRUE;
  }
  return FALSE;
}

bool MainWindow::is_autostart_enabled() {
  const char* home = std::getenv("HOME");
  if (!home || !*home) return false;
  std::filesystem::path p =
      std::filesystem::path(home) / ".config" / "autostart" / "apc-ups-monitor.desktop";
  return std::filesystem::exists(p);
}

bool MainWindow::set_autostart_enabled(bool enable) {
  const char* home = std::getenv("HOME");
  if (!home || !*home) return false;
  std::filesystem::path dir = std::filesystem::path(home) / ".config" / "autostart";
  std::filesystem::path file = dir / "apc-ups-monitor.desktop";
  std::error_code ec;

  if (!enable) {
    std::filesystem::remove(file, ec);
    return !ec;
  }

  std::filesystem::create_directories(dir, ec);
  if (ec) return false;

  std::filesystem::path exec_path =
      std::filesystem::path(home) / ".local" / "bin" / "apc-ups-monitor";
  std::string exec_cmd = std::filesystem::exists(exec_path)
                             ? (exec_path.string() + " --background")
                             : "apc-ups-monitor --background";

  std::ofstream out(file);
  if (!out.is_open()) return false;
  out << "[Desktop Entry]\n"
      << "Type=Application\n"
      << "Name=Monitor de No-Break APC\n"
      << "Comment=Monitora o no-break APC na bandeja do sistema\n"
      << "Exec=" << exec_cmd << "\n"
      << "Icon=apc-ups-monitor\n"
      << "Terminal=false\n"
      << "Categories=System;Monitor;Utility;\n"
      << "X-GNOME-Autostart-enabled=true\n";
  return out.good();
}

void MainWindow::load_css() {
  GtkCssProvider* provider = gtk_css_provider_new();
  std::vector<std::string> candidates = {
      "data/style.css",
      "../data/style.css",
  };
  if (const char* home = std::getenv("HOME"); home && *home) {
    candidates.push_back(
        (std::filesystem::path(home) / ".local" / "share" / "apc-ups-monitor" / "style.css")
            .string());
  }
  candidates.push_back("/usr/local/share/apc-ups-monitor/style.css");
  candidates.push_back("/usr/share/apc-ups-monitor/style.css");
  bool loaded = false;
  for (const auto& path : candidates) {
    if (std::filesystem::exists(path)) {
      gtk_css_provider_load_from_path(provider, path.c_str());
      loaded = true;
      break;
    }
  }
  if (!loaded) {
    // Fallback minimal embedded CSS if launched from another cwd
    const char* fallback_css =
        ".kpi-card { background-color: @card_bg_color; border-radius: 14px; padding: 16px; "
        "border: 1px solid alpha(@card_shade_color, 0.35); }"
        ".kpi-title { font-size: 0.85em; font-weight: 600; opacity: 0.72; }"
        ".kpi-value { font-size: 1.85em; font-weight: 800; }"
        ".kpi-subtitle { font-size: 0.82em; opacity: 0.7; }"
        ".status-ok { color: #26a269; } .status-warn { color: #e5a50a; } "
        ".status-danger { color: #c01c28; } .status-accent { color: @accent_color; }"
        ".chart-card { background-color: @card_bg_color; border-radius: 14px; padding: 14px; }"
        ".diagnostic-box { background-color: alpha(#e5a50a, 0.14); border-radius: 12px; padding: 12px; }"
        ".diagnostic-box-ok { background-color: alpha(#26a269, 0.12); border-radius: 12px; padding: 12px; }"
        ".diagnostic-box-danger { background-color: alpha(#c01c28, 0.14); border-radius: 12px; padding: 12px; }";
    gtk_css_provider_load_from_string(provider, fallback_css);
  }
  gtk_style_context_add_provider_for_display(
      gdk_display_get_default(), GTK_STYLE_PROVIDER(provider),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(provider);
}

void MainWindow::build_ui() {
  window_ = ADW_APPLICATION_WINDOW(adw_application_window_new(GTK_APPLICATION(app_)));
  gtk_window_set_title(GTK_WINDOW(window_), "Monitor de No-Break APC");
  gtk_window_set_icon_name(GTK_WINDOW(window_), "apc-ups-monitor");
  gtk_window_set_default_size(GTK_WINDOW(window_), 1080, 740);
  g_signal_connect(window_, "close-request", G_CALLBACK(on_close_request), this);

  toast_overlay_ = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
  split_view_ = ADW_NAVIGATION_SPLIT_VIEW(adw_navigation_split_view_new());
  adw_navigation_split_view_set_min_sidebar_width(split_view_, 220.0);
  adw_navigation_split_view_set_max_sidebar_width(split_view_, 270.0);

  // ---- Sidebar ----
  GtkWidget* sidebar_toolbar = adw_toolbar_view_new();
  GtkWidget* sidebar_hb = adw_header_bar_new();
  GtkWidget* sidebar_title = adw_window_title_new("APC Monitor", "Linux • GTK4");
  adw_header_bar_set_title_widget(ADW_HEADER_BAR(sidebar_hb), sidebar_title);
  adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(sidebar_toolbar), sidebar_hb);

  GtkWidget* sidebar_list = gtk_list_box_new();
  sidebar_list_ = GTK_LIST_BOX(sidebar_list);
  gtk_widget_add_css_class(sidebar_list, "navigation-sidebar");
  gtk_widget_add_css_class(sidebar_list, "sidebar-list");
  gtk_list_box_set_selection_mode(GTK_LIST_BOX(sidebar_list), GTK_SELECTION_SINGLE);

  gtk_list_box_append(GTK_LIST_BOX(sidebar_list),
                      make_sidebar_row("status", "Status Atual", "battery-good-symbolic"));
  gtk_list_box_append(GTK_LIST_BOX(sidebar_list),
                      make_sidebar_row("charts", "Gráficos ao Vivo", "utilities-system-monitor-symbolic"));
  gtk_list_box_append(GTK_LIST_BOX(sidebar_list),
                      make_sidebar_row("events", "Performance e Eventos", "document-open-recent-symbolic"));
  gtk_list_box_append(GTK_LIST_BOX(sidebar_list),
                      make_sidebar_row("energy", "Utilização de Energia", "weather-clear-symbolic"));
  gtk_list_box_append(GTK_LIST_BOX(sidebar_list),
                      make_sidebar_row("maintenance", "Autoteste e Saúde", "emblem-system-symbolic"));
  gtk_list_box_append(GTK_LIST_BOX(sidebar_list),
                      make_sidebar_row("technical", "Dados Técnicos", "dialog-information-symbolic"));

  g_signal_connect(sidebar_list, "row-selected", G_CALLBACK(on_sidebar_row_selected), this);

  GtkWidget* sidebar_scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sidebar_scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sidebar_scroll), sidebar_list);
  adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(sidebar_toolbar), sidebar_scroll);

  AdwNavigationPage* sidebar_page =
      adw_navigation_page_new(sidebar_toolbar, "APC Monitor");
  adw_navigation_split_view_set_sidebar(split_view_, sidebar_page);

  // ---- Content pane ----
  GtkWidget* content_toolbar = adw_toolbar_view_new();
  GtkWidget* content_hb = adw_header_bar_new();

  GtkWidget* title_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
  GtkWidget* title_lbl = gtk_label_new("Status Atual");
  gtk_widget_add_css_class(title_lbl, "title");
  header_subtitle_ = GTK_LABEL(gtk_label_new("Conectando ao apcupsd..."));
  gtk_widget_add_css_class(GTK_WIDGET(header_subtitle_), "subtitle");
  gtk_box_append(GTK_BOX(title_box), title_lbl);
  gtk_box_append(GTK_BOX(title_box), GTK_WIDGET(header_subtitle_));
  adw_header_bar_set_title_widget(ADW_HEADER_BAR(content_hb), title_box);
  g_object_set_data(G_OBJECT(window_), "content-title-label", title_lbl);

  GtkWidget* refresh_btn = gtk_button_new_from_icon_name("view-refresh-symbolic");
  gtk_widget_set_tooltip_text(refresh_btn, "Atualizar leitura agora");
  g_signal_connect(refresh_btn, "clicked", G_CALLBACK(on_refresh_now), this);
  adw_header_bar_pack_end(ADW_HEADER_BAR(content_hb), refresh_btn);

  mute_btn_ = GTK_TOGGLE_BUTTON(gtk_toggle_button_new());
  g_signal_connect(mute_btn_, "toggled", G_CALLBACK(on_mute_toggled), this);
  adw_header_bar_pack_end(ADW_HEADER_BAR(content_hb), GTK_WIDGET(mute_btn_));

  adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(content_toolbar), content_hb);

  alert_banner_ = ADW_BANNER(adw_banner_new(""));
  adw_banner_set_revealed(alert_banner_, FALSE);
  adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(content_toolbar), GTK_WIDGET(alert_banner_));

  stack_ = GTK_STACK(gtk_stack_new());
  gtk_stack_set_transition_type(stack_, GTK_STACK_TRANSITION_TYPE_CROSSFADE);
  gtk_stack_set_transition_duration(stack_, 150);

  gtk_stack_add_named(stack_, build_status_page(), "status");
  gtk_stack_add_named(stack_, build_charts_page(), "charts");
  gtk_stack_add_named(stack_, build_events_page(), "events");
  gtk_stack_add_named(stack_, build_energy_page(), "energy");
  gtk_stack_add_named(stack_, build_maintenance_page(), "maintenance");
  gtk_stack_add_named(stack_, build_technical_page(), "technical");

  adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(content_toolbar), GTK_WIDGET(stack_));

  content_page_ = adw_navigation_page_new(content_toolbar, "Status Atual");
  adw_navigation_split_view_set_content(split_view_, content_page_);

  adw_toast_overlay_set_child(toast_overlay_, GTK_WIDGET(split_view_));
  adw_application_window_set_content(window_, GTK_WIDGET(toast_overlay_));

  // Select first row
  GtkListBoxRow* first = gtk_list_box_get_row_at_index(GTK_LIST_BOX(sidebar_list), 0);
  gtk_list_box_select_row(GTK_LIST_BOX(sidebar_list), first);
  sync_notification_controls();
}

GtkWidget* MainWindow::build_status_page() {
  GtkWidget* scroll = gtk_scrolled_window_new();
  GtkWidget* clamp = adw_clamp_new();
  adw_clamp_set_maximum_size(ADW_CLAMP(clamp), 940);

  GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 18);
  gtk_widget_set_margin_top(root, 18);
  gtk_widget_set_margin_bottom(root, 24);
  gtk_widget_set_margin_start(root, 18);
  gtk_widget_set_margin_end(root, 18);

  // 4 KPI Cards in 2x2 responsive grid
  GtkWidget* kpi_grid = gtk_grid_new();
  gtk_grid_set_row_spacing(GTK_GRID(kpi_grid), 12);
  gtk_grid_set_column_spacing(GTK_GRID(kpi_grid), 12);
  gtk_grid_set_column_homogeneous(GTK_GRID(kpi_grid), TRUE);

  gtk_grid_attach(GTK_GRID(kpi_grid),
                  make_kpi_card("ac-adapter-symbolic", "Fonte de Energia",
                                &kpi_source_val_, &kpi_source_sub_),
                  0, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(kpi_grid),
                  make_kpi_card("battery-full-symbolic", "Carga da Bateria",
                                &kpi_batt_val_, &kpi_batt_sub_),
                  1, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(kpi_grid),
                  make_kpi_card("alarm-symbolic", "Tempo Estimado de Bateria",
                                &kpi_runtime_val_, &kpi_runtime_sub_),
                  0, 1, 1, 1);
  gtk_grid_attach(GTK_GRID(kpi_grid),
                  make_kpi_card("preferences-system-power-symbolic", "Carga no No-Break",
                                &kpi_load_val_, &kpi_load_sub_),
                  1, 1, 1, 1);
  gtk_box_append(GTK_BOX(root), kpi_grid);

  // Load progress bar card (matching PowerChute's horizontal Watt gauge!)
  GtkWidget* load_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_add_css_class(load_card, "kpi-card");

  GtkWidget* load_hdr = gtk_label_new("Medidor de Carga em Watts");
  gtk_widget_add_css_class(load_hdr, "heading");
  gtk_widget_set_halign(load_hdr, GTK_ALIGN_START);

  load_bar_ = GTK_PROGRESS_BAR(gtk_progress_bar_new());
  gtk_widget_add_css_class(GTK_WIDGET(load_bar_), "load-bar");
  gtk_widget_add_css_class(GTK_WIDGET(load_bar_), "load-bar-ok");

  load_bar_caption_ = GTK_LABEL(gtk_label_new("Aguardando leitura..."));
  gtk_widget_set_halign(GTK_WIDGET(load_bar_caption_), GTK_ALIGN_START);
  gtk_label_set_wrap(load_bar_caption_, TRUE);
  gtk_widget_add_css_class(GTK_WIDGET(load_bar_caption_), "dim-label");

  gtk_box_append(GTK_BOX(load_card), load_hdr);
  gtk_box_append(GTK_BOX(load_card), GTK_WIDGET(load_bar_));
  gtk_box_append(GTK_BOX(load_card), GTK_WIDGET(load_bar_caption_));
  gtk_box_append(GTK_BOX(root), load_card);

  // Smart diagnostics summary right on dashboard
  status_diag_box_ = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 8));
  gtk_box_append(GTK_BOX(root), GTK_WIDGET(status_diag_box_));

  // Detailed electrical readings group
  GtkWidget* group = adw_preferences_group_new();
  adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(group), "Leituras Elétricas e Estado");

  auto make_row = [&](const char* title, const char* subtitle) -> AdwActionRow* {
    AdwActionRow* row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    adw_action_row_set_subtitle(row, subtitle);
    GtkWidget* val = gtk_label_new("—");
    gtk_widget_add_css_class(val, "mono-value");
    gtk_widget_set_valign(val, GTK_ALIGN_CENTER);
    adw_action_row_add_suffix(row, val);
    g_object_set_data(G_OBJECT(row), "val-label", val);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), GTK_WIDGET(row));
    return row;
  };

  row_line_v_ = make_row("Tensão de Entrada (AC)", "Faixa aceita antes de transferir para bateria");
  row_batt_v_ = make_row("Tensão Real da Bateria", "Essencial para avaliar a saúde das células");
  row_energy_rate_ = make_row("Taxa de Utilização de Energia", "Consumo projetado para 24h na carga atual");
  row_last_xfer_ = make_row("Última Transferência para Bateria", "Motivo reportado pelo no-break");
  row_selftest_ = make_row("Resultado do Último Autoteste", "Estado reportado pelo firmware");
  row_xfers_count_ = make_row("Transferências nesta Sessão", "Contagem e tempo acumulado na bateria");
  row_extra_sensors_ = make_row("Sensores Extras", "Saída AC, frequência e temperatura (se suportados)");

  gtk_box_append(GTK_BOX(root), group);

  adw_clamp_set_child(ADW_CLAMP(clamp), root);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), clamp);
  return scroll;
}

GtkWidget* MainWindow::build_charts_page() {
  GtkWidget* scroll = gtk_scrolled_window_new();
  GtkWidget* clamp = adw_clamp_new();
  adw_clamp_set_maximum_size(ADW_CLAMP(clamp), 980);

  GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  gtk_widget_set_margin_top(root, 16);
  gtk_widget_set_margin_bottom(root, 24);
  gtk_widget_set_margin_start(root, 18);
  gtk_widget_set_margin_end(root, 18);

  GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget* lbl = gtk_label_new("Janela de histórico:");
  gtk_widget_add_css_class(lbl, "heading");
  gtk_widget_set_halign(lbl, GTK_ALIGN_START);
  gtk_widget_set_hexpand(lbl, TRUE);

  const char* ranges[] = {"Ao vivo (5 minutos)", "Última 1 hora", "Últimas 6 horas",
                          "Últimas 24 horas", nullptr};
  chart_range_dd_ = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(ranges));
  gtk_drop_down_set_selected(chart_range_dd_, 0);
  g_signal_connect(chart_range_dd_, "notify::selected", G_CALLBACK(on_chart_range_changed), this);

  gtk_box_append(GTK_BOX(bar), lbl);
  gtk_box_append(GTK_BOX(bar), GTK_WIDGET(chart_range_dd_));
  gtk_box_append(GTK_BOX(root), bar);

  chart_voltage_ = std::make_unique<ChartWidget>("Tensão de Entrada da Rede (AC)", "V",
                                                 0.21, 0.52, 0.89);
  chart_watts_ = std::make_unique<ChartWidget>("Potência Fornecida (Carga)", "W",
                                               0.15, 0.64, 0.41);
  chart_batt_v_ = std::make_unique<ChartWidget>("Tensão do Banco de Baterias", "V",
                                                0.90, 0.65, 0.04);
  chart_batt_pct_ = std::make_unique<ChartWidget>("Carga da Bateria", "%",
                                                  0.57, 0.25, 0.67);
  chart_batt_pct_->set_y_bounds(0.0, 100.0, false);

  gtk_box_append(GTK_BOX(root), chart_voltage_->widget());
  gtk_box_append(GTK_BOX(root), chart_watts_->widget());
  gtk_box_append(GTK_BOX(root), chart_batt_v_->widget());
  gtk_box_append(GTK_BOX(root), chart_batt_pct_->widget());

  adw_clamp_set_child(ADW_CLAMP(clamp), root);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), clamp);
  return scroll;
}

GtkWidget* MainWindow::build_events_page() {
  GtkWidget* scroll = gtk_scrolled_window_new();
  GtkWidget* clamp = adw_clamp_new();
  adw_clamp_set_maximum_size(ADW_CLAMP(clamp), 940);

  GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
  gtk_widget_set_margin_top(root, 16);
  gtk_widget_set_margin_bottom(root, 24);
  gtk_widget_set_margin_start(root, 18);
  gtk_widget_set_margin_end(root, 18);

  GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget* title = gtk_label_new("Histórico de Problemas de Energia e Comunicação");
  gtk_widget_add_css_class(title, "title-3");
  gtk_widget_set_halign(title, GTK_ALIGN_START);
  gtk_widget_set_hexpand(title, TRUE);

  const char* periods[] = {"Última Semana", "Últimas 4 Semanas", "Todo o Registro", nullptr};
  events_period_dd_ = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(periods));
  gtk_drop_down_set_selected(events_period_dd_, 1);
  g_signal_connect(events_period_dd_, "notify::selected", G_CALLBACK(on_events_filter_changed),
                   this);

  gtk_box_append(GTK_BOX(bar), title);
  gtk_box_append(GTK_BOX(bar), GTK_WIDGET(events_period_dd_));
  gtk_box_append(GTK_BOX(root), bar);

  GtkWidget* grid = gtk_grid_new();
  gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
  gtk_grid_set_row_spacing(GTK_GRID(grid), 12);
  gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);

  GtkLabel* dummy1 = nullptr;
  GtkLabel* dummy2 = nullptr;
  GtkLabel* dummy3 = nullptr;
  GtkLabel* dummy4 = nullptr;
  gtk_grid_attach(GTK_GRID(grid),
                  make_kpi_card("weather-storm-symbolic", "Quedas de Energia",
                                &ev_power_fail_lbl_, &dummy1),
                  0, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(grid),
                  make_kpi_card("network-offline-symbolic", "Perdas de Comunicação USB",
                                &ev_comm_lost_lbl_, &dummy2),
                  1, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(grid),
                  make_kpi_card("emblem-default-symbolic", "Autotestes Registrados",
                                &ev_selftest_lbl_, &dummy3),
                  0, 1, 1, 1);
  gtk_grid_attach(GTK_GRID(grid),
                  make_kpi_card("alarm-symbolic", "Tempo Acumulado na Bateria",
                                &ev_onbatt_time_lbl_, &dummy4),
                  1, 1, 1, 1);
  gtk_label_set_text(dummy1, "Eventos de falta de energia AC");
  gtk_label_set_text(dummy2, "Desconexões do cabo/USB do no-break");
  gtk_label_set_text(dummy3, "Autotestes no log do apcupsd");
  gtk_label_set_text(dummy4, "Acumulado nesta sessão do daemon");
  gtk_box_append(GTK_BOX(root), grid);

  // Black-box sudden-drop anomalies section
  GtkWidget* anom_hdr_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget* anom_title =
      gtk_label_new("Alertas de Queda Brusca e Caixa-Preta (Gravado no SQLite)");
  gtk_widget_add_css_class(anom_title, "heading");
  gtk_widget_set_halign(anom_title, GTK_ALIGN_START);
  gtk_widget_set_hexpand(anom_title, TRUE);

  GtkWidget* clear_anom_btn = gtk_button_new_with_label("Limpar Alertas");
  g_signal_connect(clear_anom_btn, "clicked", G_CALLBACK(on_clear_anomalies), this);
  gtk_box_append(GTK_BOX(anom_hdr_box), anom_title);
  gtk_box_append(GTK_BOX(anom_hdr_box), clear_anom_btn);
  gtk_box_append(GTK_BOX(root), anom_hdr_box);

  anomalies_listbox_ = GTK_LIST_BOX(gtk_list_box_new());
  gtk_widget_add_css_class(GTK_WIDGET(anomalies_listbox_), "boxed-list");
  gtk_list_box_set_selection_mode(anomalies_listbox_, GTK_SELECTION_NONE);
  gtk_box_append(GTK_BOX(root), GTK_WIDGET(anomalies_listbox_));

  GtkWidget* log_title = gtk_label_new("Linha do Tempo (/var/log/apcupsd.events)");
  gtk_widget_add_css_class(log_title, "heading");
  gtk_widget_set_halign(log_title, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(root), log_title);

  events_listbox_ = GTK_LIST_BOX(gtk_list_box_new());
  gtk_widget_add_css_class(GTK_WIDGET(events_listbox_), "boxed-list");
  gtk_list_box_set_selection_mode(events_listbox_, GTK_SELECTION_NONE);
  gtk_box_append(GTK_BOX(root), GTK_WIDGET(events_listbox_));

  adw_clamp_set_child(ADW_CLAMP(clamp), root);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), clamp);
  return scroll;
}

GtkWidget* MainWindow::build_energy_page() {
  GtkWidget* scroll = gtk_scrolled_window_new();
  GtkWidget* clamp = adw_clamp_new();
  adw_clamp_set_maximum_size(ADW_CLAMP(clamp), 940);

  GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
  gtk_widget_set_margin_top(root, 16);
  gtk_widget_set_margin_bottom(root, 24);
  gtk_widget_set_margin_start(root, 18);
  gtk_widget_set_margin_end(root, 18);

  GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget* title = gtk_label_new("Utilização de Energia e Custo Estimado");
  gtk_widget_add_css_class(title, "title-3");
  gtk_widget_set_halign(title, GTK_ALIGN_START);
  gtk_widget_set_hexpand(title, TRUE);

  const char* periods[] = {"Últimas 24 Horas", "Últimos 7 Dias", "Últimos 30 Dias (Mês)", nullptr};
  energy_period_dd_ = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(periods));
  gtk_drop_down_set_selected(energy_period_dd_, 2);
  g_signal_connect(energy_period_dd_, "notify::selected", G_CALLBACK(on_energy_period_changed),
                   this);

  gtk_box_append(GTK_BOX(bar), title);
  gtk_box_append(GTK_BOX(bar), GTK_WIDGET(energy_period_dd_));
  gtk_box_append(GTK_BOX(root), bar);

  GtkWidget* grid = gtk_grid_new();
  gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
  gtk_grid_set_row_spacing(GTK_GRID(grid), 12);
  gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);

  GtkLabel* sub1 = nullptr;
  GtkLabel* sub2 = nullptr;
  GtkLabel* sub3 = nullptr;
  GtkLabel* sub4 = nullptr;
  gtk_grid_attach(GTK_GRID(grid),
                  make_kpi_card("weather-clear-symbolic", "Consumo Acumulado",
                                &en_kwh_val_, &sub1),
                  0, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(grid),
                  make_kpi_card("emblem-favorite-symbolic", "Custo no Período",
                                &en_cost_val_, &sub2),
                  1, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(grid),
                  make_kpi_card("weather-overcast-symbolic", "Emissões de CO₂",
                                &en_co2_val_, &sub3),
                  0, 1, 1, 1);
  gtk_grid_attach(GTK_GRID(grid),
                  make_kpi_card("preferences-system-power-symbolic", "Potência Média / Pico",
                                &en_avg_w_val_, &sub4),
                  1, 1, 1, 1);
  gtk_label_set_text(sub1, "Integrado a partir das leituras reais em Watts");
  gtk_label_set_text(sub2, "Baseado na tarifa configurada abaixo");
  gtk_label_set_text(sub3, "Baseado no fator de emissão configurado");
  gtk_label_set_text(sub4, "Média e pico registrados no período");
  gtk_box_append(GTK_BOX(root), grid);

  GtkWidget* eq_group = adw_preferences_group_new();
  adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(eq_group),
                                  "Projeções e Equivalências");

  auto make_eq_row = [&](const char* t, const char* s) -> AdwActionRow* {
    AdwActionRow* r = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(r), t);
    adw_action_row_set_subtitle(r, s);
    GtkWidget* v = gtk_label_new("—");
    gtk_widget_add_css_class(v, "mono-value");
    adw_action_row_add_suffix(r, v);
    g_object_set_data(G_OBJECT(r), "val-label", v);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(eq_group), GTK_WIDGET(r));
    return r;
  };

  en_proj_month_row_ = make_eq_row("Projeção Mensal (na carga atual)",
                                   "Estimativa se o consumo atual se mantiver 24h/dia por 30 dias");
  en_equiv_lamp_row_ = make_eq_row("Equivalente em Lâmpada LED (10 W)",
                                   "Tempo que uma lâmpada residencial ficaria acesa");
  en_equiv_car_row_ = make_eq_row("Equivalente em Carro a Gasolina",
                                  "Distância equivalente em emissões de CO₂ (~120 g/km)");
  en_tracked_row_ = make_eq_row("Tempo Monitorado no Período",
                                "Horas efetivamente gravadas no histórico SQLite");
  gtk_box_append(GTK_BOX(root), eq_group);

  // Tariff settings group
  GtkWidget* cfg_group = adw_preferences_group_new();
  adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(cfg_group),
                                  "Configuração de Tarifa e Emissões");

  spin_kwh_cost_ = ADW_SPIN_ROW(adw_spin_row_new_with_range(0.05, 10.0, 0.01));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(spin_kwh_cost_), "Custo da Energia (R$ / kWh)");
  adw_action_row_set_subtitle(ADW_ACTION_ROW(spin_kwh_cost_),
                              "Consulte o valor do kWh na sua conta de luz");
  adw_spin_row_set_digits(spin_kwh_cost_, 2);
  adw_spin_row_set_value(spin_kwh_cost_, settings_.kwh_cost_brl);
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(cfg_group), GTK_WIDGET(spin_kwh_cost_));

  spin_co2_factor_ = ADW_SPIN_ROW(adw_spin_row_new_with_range(0.0, 1000.0, 5.0));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(spin_co2_factor_),
                                "Fator de Emissão (g CO₂ / kWh)");
  adw_action_row_set_subtitle(ADW_ACTION_ROW(spin_co2_factor_),
                              "Brasil (média SIN): ~70 g/kWh • EUA/Global: ~400 g/kWh");
  adw_spin_row_set_digits(spin_co2_factor_, 0);
  adw_spin_row_set_value(spin_co2_factor_, settings_.co2_grams_per_kwh);
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(cfg_group), GTK_WIDGET(spin_co2_factor_));

  GtkWidget* save_btn = gtk_button_new_with_label("Salvar Tarifa e Recalcular");
  gtk_widget_add_css_class(save_btn, "suggested-action");
  gtk_widget_set_halign(save_btn, GTK_ALIGN_END);
  gtk_widget_set_margin_top(save_btn, 8);
  g_signal_connect(save_btn, "clicked", G_CALLBACK(on_save_energy_settings), this);

  gtk_box_append(GTK_BOX(root), cfg_group);
  gtk_box_append(GTK_BOX(root), save_btn);

  adw_clamp_set_child(ADW_CLAMP(clamp), root);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), clamp);
  return scroll;
}

GtkWidget* MainWindow::build_maintenance_page() {
  GtkWidget* scroll = gtk_scrolled_window_new();
  GtkWidget* clamp = adw_clamp_new();
  adw_clamp_set_maximum_size(ADW_CLAMP(clamp), 940);

  GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 18);
  gtk_widget_set_margin_top(root, 16);
  gtk_widget_set_margin_bottom(root, 24);
  gtk_widget_set_margin_start(root, 18);
  gtk_widget_set_margin_end(root, 18);

  GtkWidget* diag_hdr = gtk_label_new("Diagnóstico Inteligente de Saúde");
  gtk_widget_add_css_class(diag_hdr, "title-3");
  gtk_widget_set_halign(diag_hdr, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(root), diag_hdr);

  maint_diag_box_ = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 10));
  gtk_box_append(GTK_BOX(root), GTK_WIDGET(maint_diag_box_));

  // Protection thresholds read directly from UPS EEPROM / apcupsd
  GtkWidget* prot_group = adw_preferences_group_new();
  adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(prot_group),
                                  "Parâmetros de Proteção Atuais do No-Break");
  adw_preferences_group_set_description(
      ADW_PREFERENCES_GROUP(prot_group),
      "Valores lidos em tempo real do firmware do no-break e do serviço apcupsd.");

  auto make_row = [&](const char* t, const char* s) -> AdwActionRow* {
    AdwActionRow* r = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(r), t);
    adw_action_row_set_subtitle(r, s);
    GtkWidget* v = gtk_label_new("—");
    gtk_widget_add_css_class(v, "mono-value");
    adw_action_row_add_suffix(r, v);
    g_object_set_data(G_OBJECT(r), "val-label", v);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(prot_group), GTK_WIDGET(r));
    return r;
  };

  m_sense_row_ = make_row("Sensibilidade da Rede (SENSE)",
                          "Quão rápido o no-break comuta diante de oscilações");
  m_voltage_window_row_ = make_row("Faixa de Tensão Aceita (LOTRANS – HITRANS)",
                                   "Abaixo ou acima dessa faixa, o no-break entra na bateria");
  m_alarm_row_ = make_row("Alarme Sonoro (ALARMDEL)",
                          "Comportamento do bipe quando falta energia");
  m_shutdown_row_ = make_row("Critério de Desligamento do PC (MBATTCHG / MINTIMEL)",
                             "Quando o apcupsd inicia o desligamento seguro do sistema");
  m_battdate_row_ = make_row("Data Registrada da Bateria (BATTDATE)",
                             "Recomenda-se revisar ou trocar a bateria a cada 2–3 anos");
  gtk_box_append(GTK_BOX(root), prot_group);

  // Interactive apctest / maintenance tools
  GtkWidget* tools_group = adw_preferences_group_new();
  adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(tools_group),
                                  "Autoteste, Calibração e Alteração de EEPROM");
  adw_preferences_group_set_description(
      ADW_PREFERENCES_GROUP(tools_group),
      "No Linux, comandos de escrita no no-break APC (executar autoteste manual, alterar "
      "sensibilidade, silenciar alarme, ajustar tensão de transferência e atualizar data da "
      "bateria) são feitos via utilitário oficial apctest, que requer parar o apcupsd "
      "temporariamente com privilégios de administrador.");

  AdwActionRow* apctest_row = ADW_ACTION_ROW(adw_action_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(apctest_row),
                                "Abrir Assistente Interativo apctest no Terminal");
  adw_action_row_set_subtitle(
      apctest_row,
      "Para o apcupsd temporariamente, executa sudo apctest e reinicia o serviço ao sair");

  GtkWidget* run_btn = gtk_button_new_with_label("Abrir apctest");
  gtk_widget_add_css_class(run_btn, "suggested-action");
  gtk_widget_set_valign(run_btn, GTK_ALIGN_CENTER);
  g_signal_connect(run_btn, "clicked", G_CALLBACK(on_open_apctest_terminal), this);
  adw_action_row_add_suffix(apctest_row, run_btn);
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(tools_group), GTK_WIDGET(apctest_row));

  gtk_box_append(GTK_BOX(root), tools_group);

  adw_clamp_set_child(ADW_CLAMP(clamp), root);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), clamp);
  return scroll;
}

GtkWidget* MainWindow::build_technical_page() {
  GtkWidget* scroll = gtk_scrolled_window_new();
  GtkWidget* clamp = adw_clamp_new();
  adw_clamp_set_maximum_size(ADW_CLAMP(clamp), 940);

  GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 18);
  gtk_widget_set_margin_top(root, 16);
  gtk_widget_set_margin_bottom(root, 24);
  gtk_widget_set_margin_start(root, 18);
  gtk_widget_set_margin_end(root, 18);

  // Connection & preferences
  GtkWidget* conn_group = adw_preferences_group_new();
  adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(conn_group),
                                  "Conexão com o Serviço apcupsd e Notificações");

  entry_host_ = ADW_ENTRY_ROW(adw_entry_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(entry_host_), "Endereço NIS (Host)");
  gtk_editable_set_text(GTK_EDITABLE(entry_host_), settings_.host.c_str());
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(conn_group), GTK_WIDGET(entry_host_));

  spin_port_ = ADW_SPIN_ROW(adw_spin_row_new_with_range(1, 65535, 1));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(spin_port_), "Porta NIS");
  adw_spin_row_set_value(spin_port_, settings_.port);
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(conn_group), GTK_WIDGET(spin_port_));

  spin_poll_ = ADW_SPIN_ROW(adw_spin_row_new_with_range(1, 60, 1));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(spin_poll_),
                                "Intervalo de Atualização (segundos)");
  adw_spin_row_set_value(spin_poll_, settings_.poll_interval_sec);
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(conn_group), GTK_WIDGET(spin_poll_));

  switch_notify_ = ADW_SWITCH_ROW(adw_switch_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(switch_notify_),
                                "Notificações na Área de Trabalho");
  adw_action_row_set_subtitle(ADW_ACTION_ROW(switch_notify_),
                              "Alertar imediatamente em quedas de energia, bateria baixa ou perda USB");
  adw_switch_row_set_active(switch_notify_, settings_.notifications_enabled);
  g_signal_connect(switch_notify_, "notify::active", G_CALLBACK(on_notify_switch_changed), this);
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(conn_group), GTK_WIDGET(switch_notify_));

  switch_close_tray_ = ADW_SWITCH_ROW(adw_switch_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(switch_close_tray_),
                                "Manter na Bandeja ao Fechar a Janela");
  adw_action_row_set_subtitle(
      ADW_ACTION_ROW(switch_close_tray_),
      "Ao clicar no X, oculta para o ícone ao lado do relógio e continua gravando o histórico");
  adw_switch_row_set_active(switch_close_tray_, settings_.close_to_tray);
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(conn_group), GTK_WIDGET(switch_close_tray_));

  switch_autostart_ = ADW_SWITCH_ROW(adw_switch_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(switch_autostart_),
                                "Iniciar Automaticamente com o ZorinOS");
  adw_action_row_set_subtitle(
      ADW_ACTION_ROW(switch_autostart_),
      "Abre silenciosamente na bandeja ao iniciar a sessão do sistema");
  adw_switch_row_set_active(switch_autostart_, is_autostart_enabled());
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(conn_group), GTK_WIDGET(switch_autostart_));

  switch_drop_detector_ = ADW_SWITCH_ROW(adw_switch_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(switch_drop_detector_),
                                "Detector de Quedas Bruscas e Caixa-Preta");
  adw_action_row_set_subtitle(
      ADW_ACTION_ROW(switch_drop_detector_),
      "Registra imediatamente quedas súbitas de tensão AC, bateria, autonomia e reinícios inesperados");
  adw_switch_row_set_active(switch_drop_detector_, settings_.drop_detector_enabled);
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(conn_group), GTK_WIDGET(switch_drop_detector_));

  spin_line_v_drop_ = ADW_SPIN_ROW(adw_spin_row_new_with_range(1.0, 40.0, 0.5));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(spin_line_v_drop_),
                                "Limiar de Queda Brusca na Rede AC (Volts)");
  adw_action_row_set_subtitle(ADW_ACTION_ROW(spin_line_v_drop_),
                              "Dispara alerta se a tensão da tomada cair esse valor entre leituras");
  adw_spin_row_set_digits(spin_line_v_drop_, 1);
  adw_spin_row_set_value(spin_line_v_drop_, settings_.line_v_drop_threshold);
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(conn_group), GTK_WIDGET(spin_line_v_drop_));

  spin_batt_v_drop_ = ADW_SPIN_ROW(adw_spin_row_new_with_range(0.1, 5.0, 0.1));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(spin_batt_v_drop_),
                                "Limiar de Queda Brusca na Bateria (Volts)");
  adw_action_row_set_subtitle(ADW_ACTION_ROW(spin_batt_v_drop_),
                              "Detecta afundamento de tensão das baterias sob carga ou autoteste");
  adw_spin_row_set_digits(spin_batt_v_drop_, 1);
  adw_spin_row_set_value(spin_batt_v_drop_, settings_.batt_v_drop_threshold);
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(conn_group), GTK_WIDGET(spin_batt_v_drop_));

  db_path_row_ = ADW_ACTION_ROW(adw_action_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(db_path_row_), "Banco de Dados de Histórico");
  adw_action_row_set_subtitle(db_path_row_, storage_.db_path().c_str());
  adw_preferences_group_add(ADW_PREFERENCES_GROUP(conn_group), GTK_WIDGET(db_path_row_));

  GtkWidget* btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_set_halign(btn_row, GTK_ALIGN_END);

  GtkWidget* copy_btn = gtk_button_new_with_label("Copiar Relatório de Diagnóstico");
  g_signal_connect(copy_btn, "clicked", G_CALLBACK(on_copy_report), this);

  GtkWidget* save_btn = gtk_button_new_with_label("Aplicar Configurações");
  gtk_widget_add_css_class(save_btn, "suggested-action");
  g_signal_connect(save_btn, "clicked", G_CALLBACK(on_save_connection_settings), this);

  gtk_box_append(GTK_BOX(btn_row), copy_btn);
  gtk_box_append(GTK_BOX(btn_row), save_btn);

  gtk_box_append(GTK_BOX(root), conn_group);
  gtk_box_append(GTK_BOX(root), btn_row);

  // Raw fields table
  GtkWidget* raw_hdr = gtk_label_new("Todos os Campos Brutos do Protocolo apcupsd");
  gtk_widget_add_css_class(raw_hdr, "heading");
  gtk_widget_set_halign(raw_hdr, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(root), raw_hdr);

  tech_listbox_ = GTK_LIST_BOX(gtk_list_box_new());
  gtk_widget_add_css_class(GTK_WIDGET(tech_listbox_), "boxed-list");
  gtk_list_box_set_selection_mode(tech_listbox_, GTK_SELECTION_NONE);
  gtk_box_append(GTK_BOX(root), GTK_WIDGET(tech_listbox_));

  adw_clamp_set_child(ADW_CLAMP(clamp), root);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), clamp);
  return scroll;
}

void MainWindow::schedule_poll() {
  if (poll_timer_id_ != 0) {
    g_source_remove(poll_timer_id_);
  }
  poll_timer_id_ = g_timeout_add_seconds(static_cast<guint>(settings_.poll_interval_sec),
                                         on_poll_timeout, this);
}

gboolean MainWindow::on_poll_timeout(gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  self->trigger_poll_async();
  return G_SOURCE_CONTINUE;
}

void MainWindow::trigger_poll_async() {
  if (poll_in_flight_) return;
  poll_in_flight_ = true;

  auto* payload = new PollPayload();
  payload->host = settings_.host;
  payload->port = settings_.port;

  GTask* task = g_task_new(nullptr, nullptr, on_poll_finished, this);
  g_task_set_task_data(task, payload, [](gpointer p) { delete static_cast<PollPayload*>(p); });
  g_task_run_in_thread(task, on_poll_thread);
  g_object_unref(task);
}

void MainWindow::on_poll_thread(GTask* task, gpointer /*source_object*/, gpointer task_data,
                                GCancellable* /*cancellable*/) {
  auto* payload = static_cast<PollPayload*>(task_data);
  ApcupsdClient worker_client(payload->host, payload->port);
  payload->status = worker_client.query_status();
  payload->events = worker_client.read_events_file("/var/log/apcupsd.events", 400);
  g_task_return_boolean(task, TRUE);
}

void MainWindow::on_poll_finished(GObject* /*source_object*/, GAsyncResult* res,
                                  gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  self->poll_in_flight_ = false;
  GTask* task = G_TASK(res);
  auto* payload = static_cast<PollPayload*>(g_task_get_task_data(task));
  if (!payload) return;
  self->apply_poll_result(payload->status, payload->events);
}

void MainWindow::apply_poll_result(const UpsStatus& st,
                                   const std::vector<UpsEvent>& events) {
  last_status_ = st;
  last_events_ = events;

  if (st.connected) {
    storage_.record_sample(st);
    detect_sudden_drops(st);
  }
  maybe_send_notification(st);

  // Header subtitle
  if (st.connected) {
    std::string sub = (st.model.empty() ? st.ups_name : st.model) + "  •  " +
                      ApcupsdClient::translate_status(st);
    gtk_label_set_text(header_subtitle_, sub.c_str());
  } else {
    gtk_label_set_text(header_subtitle_, "Desconectado do serviço apcupsd");
  }

  // Top alert banner (mirrors PowerChute's warning bar, upgraded for GNOME!)
  auto findings = ApcupsdClient::analyze_health(st, events);
  bool show_banner = false;
  std::string banner_msg;
  for (const auto& f : findings) {
    if (f.severity == DiagnosticSeverity::Critical) {
      show_banner = true;
      banner_msg = "⚠ " + f.title;
      break;
    }
  }
  if (!show_banner) {
    for (const auto& f : findings) {
      if (f.severity == DiagnosticSeverity::Warning) {
        show_banner = true;
        banner_msg = "⚠ " + f.title;
        break;
      }
    }
  }
  adw_banner_set_title(alert_banner_, banner_msg.c_str());
  adw_banner_set_revealed(alert_banner_, show_banner);

  if (tray_) {
    tray_->update(st, show_banner);
  }

  update_status_view();
  update_charts_view();
  update_events_view();
  update_energy_view();
  update_maintenance_view();
  update_technical_view();
}

void MainWindow::maybe_send_notification(const UpsStatus& st) {
  if (!settings_.notifications_enabled) return;

  std::string cur_state;
  if (!st.connected) cur_state = "DISCONNECTED";
  else if (st.is_comm_lost()) cur_state = "COMMLOST";
  else if (st.is_on_battery() && st.is_low_battery()) cur_state = "LOWBATT";
  else if (st.is_on_battery()) cur_state = "ONBATT";
  else if (st.is_overload()) cur_state = "OVERLOAD";
  else if (st.is_online()) cur_state = "ONLINE";
  else cur_state = st.status_raw;

  if (prev_power_state_.empty()) {
    prev_power_state_ = cur_state;
    return;
  }
  if (cur_state == prev_power_state_) return;

  std::string title = "Monitor de No-Break APC";
  std::string body;
  GNotificationPriority prio = G_NOTIFICATION_PRIORITY_NORMAL;

  if (cur_state == "ONBATT") {
    title = "⚡ Queda de Energia — No-Break na Bateria";
    body = "Autonomia estimada: " + fmt_double(st.time_left_min, 1) +
           " min (" + fmt_double(st.batt_charge_pct, 0) + "% de carga).";
    prio = G_NOTIFICATION_PRIORITY_URGENT;
  } else if (cur_state == "LOWBATT") {
    title = "🔴 Bateria Crítica no No-Break!";
    body = "Salve seus documentos imediatamente. Desligamento iminente.";
    prio = G_NOTIFICATION_PRIORITY_URGENT;
  } else if (cur_state == "ONLINE" &&
             (prev_power_state_ == "ONBATT" || prev_power_state_ == "LOWBATT")) {
    title = "✅ Energia AC Restaurada";
    body = "O no-break retornou à rede elétrica (" + fmt_double(st.line_v, 1) + " V).";
  } else if (cur_state == "COMMLOST" || cur_state == "DISCONNECTED") {
    title = "⚠️ Comunicação com o No-Break Perdida";
    body = "Verifique a conexão USB ou o serviço apcupsd.";
    prio = G_NOTIFICATION_PRIORITY_HIGH;
  } else if (cur_state == "OVERLOAD") {
    title = "⚠️ Sobrecarga no No-Break!";
    body = "Carga atual em " + fmt_double(st.load_pct, 0) + "% (" +
           fmt_double(st.load_watts, 0) + " W).";
    prio = G_NOTIFICATION_PRIORITY_URGENT;
  }

  prev_power_state_ = cur_state;
  if (!body.empty()) {
    GNotification* notif = g_notification_new(title.c_str());
    g_notification_set_body(notif, body.c_str());
    g_notification_set_priority(notif, prio);
    g_application_send_notification(G_APPLICATION(app_), "ups-state-change", notif);
    g_object_unref(notif);
  }
}

void MainWindow::send_anomaly_notification(const AnomalyRecord& rec) {
  if (!settings_.notifications_enabled) return;
  std::time_t now = std::time(nullptr);
  auto it = anomaly_last_notif_.find(rec.kind);
  if (it != anomaly_last_notif_.end() && (now - it->second) < 15) {
    return;
  }
  anomaly_last_notif_[rec.kind] = now;

  GNotification* notif = g_notification_new(("⚠ " + rec.title).c_str());
  g_notification_set_body(notif, rec.detail.c_str());
  g_notification_set_priority(
      notif, rec.severity == "critical" ? G_NOTIFICATION_PRIORITY_URGENT
                                        : G_NOTIFICATION_PRIORITY_HIGH);
  g_application_send_notification(G_APPLICATION(app_), ("ups-anom-" + rec.kind).c_str(), notif);
  g_object_unref(notif);
}

void MainWindow::sync_notification_controls() {
  syncing_notify_ui_ = true;
  bool muted = !settings_.notifications_enabled;

  if (mute_btn_) {
    gtk_toggle_button_set_active(mute_btn_, muted);
    gtk_button_set_icon_name(GTK_BUTTON(mute_btn_),
                             muted ? "notifications-disabled-symbolic"
                                   : "notifications-symbolic");
    gtk_widget_set_tooltip_text(
        GTK_WIDGET(mute_btn_),
        muted ? "Notificações silenciadas (clique para reativar)"
              : "Silenciar notificações");
  }
  if (switch_notify_) {
    adw_switch_row_set_active(switch_notify_, settings_.notifications_enabled);
  }
  if (tray_) {
    tray_->set_notifications_muted(muted);
  }
  syncing_notify_ui_ = false;
}

void MainWindow::set_notifications_enabled(bool enabled, bool show_feedback) {
  if (settings_.notifications_enabled == enabled) {
    sync_notification_controls();
    return;
  }
  settings_.notifications_enabled = enabled;
  storage_.save_settings(settings_);
  sync_notification_controls();

  if (!enabled) {
    g_application_withdraw_notification(G_APPLICATION(app_), "ups-state-change");
    g_application_withdraw_notification(G_APPLICATION(app_), "ups-blackbox-crash");
    for (const auto& [kind, _] : anomaly_last_notif_) {
      g_application_withdraw_notification(G_APPLICATION(app_), ("ups-anom-" + kind).c_str());
    }
  }

  if (show_feedback) {
    show_toast(enabled ? "Notificações reativadas" : "Notificações silenciadas");
  }
}

void MainWindow::detect_sudden_drops(const UpsStatus& st) {
  if (!settings_.drop_detector_enabled || !st.connected) return;

  if (!has_prev_connected_) {
    prev_connected_status_ = st;
    has_prev_connected_ = true;
    return;
  }

  const auto& prev = prev_connected_status_;
  auto log_anom = [&](const std::string& kind, const std::string& severity,
                      const std::string& title, const std::string& detail) {
    AnomalyRecord rec;
    rec.timestamp = std::time(nullptr);
    rec.kind = kind;
    rec.severity = severity;
    rec.title = title;
    rec.detail = detail;
    rec.line_v = st.line_v;
    rec.load_watts = st.load_watts;
    rec.batt_v = st.batt_v;
    rec.batt_charge = st.batt_charge_pct;
    rec.time_left_min = st.time_left_min;
    storage_.record_anomaly(rec);
    send_anomaly_notification(rec);
  };

  // 1. Sudden AC line voltage drop
  double line_drop = prev.line_v - st.line_v;
  if (prev.line_v > 0.0 && st.line_v > 0.0 && line_drop >= settings_.line_v_drop_threshold) {
    bool critical = (st.lo_trans_v > 0.0 && st.line_v <= st.lo_trans_v + 10.0) || line_drop >= 12.0;
    log_anom("LINEV_DROP", critical ? "critical" : "warn",
             "Queda brusca na tensão da rede AC",
             "Rede caiu de " + fmt_double(prev.line_v, 1) + " V para " +
                 fmt_double(st.line_v, 1) + " V (-" + fmt_double(line_drop, 1) +
                 " V) • Carga: " + fmt_double(st.load_watts, 0) + " W • Bateria: " +
                 fmt_double(st.batt_v, 1) + " V.");
  }

  // 2. Sudden AC line voltage spike
  double line_spike = st.line_v - prev.line_v;
  if (prev.line_v > 0.0 && line_spike >= settings_.line_v_drop_threshold + 2.0) {
    bool critical = (st.hi_trans_v > 0.0 && st.line_v >= st.hi_trans_v - 10.0) || line_spike >= 15.0;
    log_anom("LINEV_SPIKE", critical ? "critical" : "warn",
             "Pico brusco de tensão na rede AC",
             "Rede saltou de " + fmt_double(prev.line_v, 1) + " V para " +
                 fmt_double(st.line_v, 1) + " V (+" + fmt_double(line_spike, 1) +
                 " V) • Carga: " + fmt_double(st.load_watts, 0) + " W.");
  }

  // 3. Sudden battery voltage sag (smoking gun for weak/degraded battery under load or self-test)
  double batt_drop = prev.batt_v - st.batt_v;
  if (prev.batt_v > 0.0 && st.batt_v > 0.0 && batt_drop >= settings_.batt_v_drop_threshold) {
    bool critical = (st.nom_batt_v > 0.0 && st.batt_v < st.nom_batt_v * 1.03) || batt_drop >= 1.0;
    log_anom("BATTV_DROP", critical ? "critical" : "warn",
             "Queda brusca na tensão da bateria",
             "Bateria caiu de " + fmt_double(prev.batt_v, 1) + " V para " +
                 fmt_double(st.batt_v, 1) + " V (-" + fmt_double(batt_drop, 1) +
                 " V) • Carga: " + fmt_double(st.load_watts, 0) + " W • Autonomia: " +
                 fmt_double(st.time_left_min, 1) + " min.");
  }

  // 4. Sudden runtime collapse
  double rt_drop = prev.time_left_min - st.time_left_min;
  if (prev.time_left_min > 0.0 && rt_drop >= 1.5) {
    bool below_min = (st.min_time_left_min > 0.0 && st.time_left_min < st.min_time_left_min);
    log_anom("TIMELEFT_DROP", below_min ? "critical" : "warn",
             "Queda súbita na autonomia estimada",
             "Autonomia caiu de " + fmt_double(prev.time_left_min, 1) + " min para " +
                 fmt_double(st.time_left_min, 1) + " min • Carga: " +
                 fmt_double(st.load_watts, 0) + " W (" + fmt_double(st.load_pct, 0) +
                 "%) • Bateria: " + fmt_double(st.batt_v, 1) + " V.");
  }

  // 5. Sudden load glitch (drop to 0% or jump >= 25%)
  if (prev.load_pct >= 10.0 && st.load_pct <= 0.1) {
    log_anom("LOAD_ZERO", "warn",
             "Leitura de carga zerou abruptamente (possível autoteste/falha)",
             "Carga caiu de " + fmt_double(prev.load_watts, 0) + " W (" +
                 fmt_double(prev.load_pct, 0) + "%) para 0 W • Rede: " +
                 fmt_double(st.line_v, 1) + " V • Bateria: " + fmt_double(st.batt_v, 1) + " V.");
  } else if (st.load_pct - prev.load_pct >= 25.0) {
    log_anom("LOAD_SPIKE", st.load_pct >= 80.0 ? "critical" : "warn",
             "Salto brusco de carga no no-break",
             "Carga subiu de " + fmt_double(prev.load_watts, 0) + " W (" +
                 fmt_double(prev.load_pct, 0) + "%) para " + fmt_double(st.load_watts, 0) +
                 " W (" + fmt_double(st.load_pct, 0) + "%) • Autonomia: " +
                 fmt_double(st.time_left_min, 1) + " min.");
  }

  // 6. Entering ONBATT / COMMLOST / OVERLOAD
  if (!prev.is_on_battery() && st.is_on_battery()) {
    log_anom("ONBATT", "critical",
             "No-break comutou para a bateria!",
             "Motivo: " + ApcupsdClient::translate_last_xfer(st.last_xfer_raw) +
                 " • Rede: " + fmt_double(st.line_v, 1) + " V • Carga: " +
                 fmt_double(st.load_watts, 0) + " W • Bateria: " + fmt_double(st.batt_v, 1) +
                 " V (" + fmt_double(st.time_left_min, 1) + " min).");
  }
  if (!prev.is_comm_lost() && st.is_comm_lost()) {
    log_anom("COMMLOST", "critical",
             "Perda de comunicação USB durante monitoramento",
             "Última leitura válida: Rede " + fmt_double(prev.line_v, 1) + " V • Carga " +
                 fmt_double(prev.load_watts, 0) + " W • Bateria " +
                 fmt_double(prev.batt_v, 1) + " V.");
  }

  prev_connected_status_ = st;
}

void MainWindow::update_status_view() {
  const auto& st = last_status_;
  auto set_row_val = [](AdwActionRow* row, const std::string& val) {
    auto* lbl = static_cast<GtkLabel*>(g_object_get_data(G_OBJECT(row), "val-label"));
    if (lbl) gtk_label_set_text(lbl, val.c_str());
  };

  if (!st.connected) {
    gtk_label_set_text(kpi_source_val_, "Offline");
    set_status_color_class(GTK_WIDGET(kpi_source_val_), "status-danger");
    gtk_label_set_text(kpi_source_sub_, "Sem resposta do apcupsd");
    gtk_label_set_text(kpi_batt_val_, "—");
    gtk_label_set_text(kpi_batt_sub_, "—");
    gtk_label_set_text(kpi_runtime_val_, "—");
    gtk_label_set_text(kpi_runtime_sub_, "—");
    gtk_label_set_text(kpi_load_val_, "—");
    gtk_label_set_text(kpi_load_sub_, "—");
    gtk_progress_bar_set_fraction(load_bar_, 0.0);
    gtk_label_set_text(load_bar_caption_, st.error_message.c_str());
    populate_diagnostics_box(status_diag_box_,
                             ApcupsdClient::analyze_health(st, last_events_));
    return;
  }

  // KPI 1: Power Source
  if (st.is_on_battery()) {
    gtk_label_set_text(kpi_source_val_, "Bateria");
    set_status_color_class(GTK_WIDGET(kpi_source_val_), "status-danger");
    gtk_label_set_text(kpi_source_sub_,
                       ("Na bateria há " + fmt_duration_sec(st.ton_batt_sec)).c_str());
  } else if (st.is_comm_lost()) {
    gtk_label_set_text(kpi_source_val_, "Sem USB");
    set_status_color_class(GTK_WIDGET(kpi_source_val_), "status-danger");
    gtk_label_set_text(kpi_source_sub_, "Comunicação perdida");
  } else {
    gtk_label_set_text(kpi_source_val_, "Energia AC");
    set_status_color_class(GTK_WIDGET(kpi_source_val_), "status-ok");
    std::string sub = "Entrada " + fmt_double(st.line_v, 1) + " V";
    if (st.nom_in_v > 0.0) sub += " (Nominal " + fmt_double(st.nom_in_v, 0) + " V)";
    gtk_label_set_text(kpi_source_sub_, sub.c_str());
  }

  // KPI 2: Battery Charge
  gtk_label_set_text(kpi_batt_val_, (fmt_double(st.batt_charge_pct, 0) + " %").c_str());
  if (st.batt_charge_pct < 30.0 || st.is_replace_batt()) {
    set_status_color_class(GTK_WIDGET(kpi_batt_val_), "status-danger");
  } else if (st.batt_charge_pct < 80.0) {
    set_status_color_class(GTK_WIDGET(kpi_batt_val_), "status-warn");
  } else {
    set_status_color_class(GTK_WIDGET(kpi_batt_val_), "status-ok");
  }
  std::string bstate = st.is_on_battery() ? "Descarregando"
                                          : (st.is_charging() ? "Carregando" : "Carregada");
  if (st.batt_v > 0.0) {
    bstate += "  •  " + fmt_double(st.batt_v, 1) + " V";
  }
  gtk_label_set_text(kpi_batt_sub_, bstate.c_str());

  // KPI 3: Estimated Runtime
  gtk_label_set_text(kpi_runtime_val_, (fmt_double(st.time_left_min, 1) + " min").c_str());
  if (st.min_time_left_min > 0.0 && st.time_left_min < st.min_time_left_min) {
    set_status_color_class(GTK_WIDGET(kpi_runtime_val_), "status-danger");
    gtk_label_set_text(
        kpi_runtime_sub_,
        ("Abaixo do mínimo (" + fmt_double(st.min_time_left_min, 0) + " min)").c_str());
  } else if (st.time_left_min < 8.0) {
    set_status_color_class(GTK_WIDGET(kpi_runtime_val_), "status-warn");
    gtk_label_set_text(kpi_runtime_sub_, "Autonomia curta na carga atual");
  } else {
    set_status_color_class(GTK_WIDGET(kpi_runtime_val_), "status-ok");
    gtk_label_set_text(kpi_runtime_sub_, "Dentro do recomendado");
  }

  // KPI 4: Load
  if (st.nom_power_w > 0.0) {
    gtk_label_set_text(kpi_load_val_, (fmt_double(st.load_watts, 0) + " W").c_str());
    gtk_label_set_text(
        kpi_load_sub_,
        (fmt_double(st.load_pct, 0) + "% de " + fmt_double(st.nom_power_w, 0) + " W").c_str());
  } else {
    gtk_label_set_text(kpi_load_val_, (fmt_double(st.load_pct, 0) + " %").c_str());
    gtk_label_set_text(kpi_load_sub_, "Capacidade utilizada");
  }
  if (st.load_pct >= 90.0) set_status_color_class(GTK_WIDGET(kpi_load_val_), "status-danger");
  else if (st.load_pct >= 75.0) set_status_color_class(GTK_WIDGET(kpi_load_val_), "status-warn");
  else set_status_color_class(GTK_WIDGET(kpi_load_val_), "status-accent");

  // Load progress bar
  double frac = std::clamp(st.load_pct / 100.0, 0.0, 1.0);
  gtk_progress_bar_set_fraction(load_bar_, frac);
  gtk_widget_remove_css_class(GTK_WIDGET(load_bar_), "load-bar-ok");
  gtk_widget_remove_css_class(GTK_WIDGET(load_bar_), "load-bar-warn");
  gtk_widget_remove_css_class(GTK_WIDGET(load_bar_), "load-bar-danger");
  if (st.load_pct >= 85.0) gtk_widget_add_css_class(GTK_WIDGET(load_bar_), "load-bar-danger");
  else if (st.load_pct >= 65.0) gtk_widget_add_css_class(GTK_WIDGET(load_bar_), "load-bar-warn");
  else gtk_widget_add_css_class(GTK_WIDGET(load_bar_), "load-bar-ok");

  std::ostringstream cap;
  cap << "Atualmente o no-break está fornecendo " << fmt_double(st.load_watts, 0) << " Watts ("
      << fmt_double(st.load_pct, 0) << "% da capacidade máxima de "
      << fmt_double(st.nom_power_w, 0) << " W). ";
  if (st.load_pct < 75.0) {
    cap << "Margem disponível: " << fmt_double(std::max(0.0, st.nom_power_w - st.load_watts), 0)
        << " W.";
  } else {
    cap << "Atenção: carga próxima ao limite do equipamento.";
  }
  gtk_label_set_text(load_bar_caption_, cap.str().c_str());

  // Diagnostics summary
  populate_diagnostics_box(status_diag_box_, ApcupsdClient::analyze_health(st, last_events_));

  // Detail rows
  set_row_val(row_line_v_, fmt_double(st.line_v, 1) + " V  (faixa " +
                               fmt_double(st.lo_trans_v, 0) + "–" +
                               fmt_double(st.hi_trans_v, 0) + " V)");
  set_row_val(row_batt_v_, fmt_double(st.batt_v, 1) + " V  (nominal " +
                               fmt_double(st.nom_batt_v, 1) + " V)");

  double kwh_day = (st.load_watts * 24.0) / 1000.0;
  double cost_day = kwh_day * settings_.kwh_cost_brl;
  set_row_val(row_energy_rate_,
              fmt_double(kwh_day, 2) + " kWh/dia  •  R$ " + fmt_double(cost_day, 2) + "/dia");

  set_row_val(row_last_xfer_, ApcupsdClient::translate_last_xfer(st.last_xfer_raw));
  set_row_val(row_selftest_, ApcupsdClient::translate_self_test(st.self_test_raw));
  set_row_val(row_xfers_count_,
              std::to_string(st.num_xfers) + "x  •  Total: " +
                  fmt_duration_sec(st.cum_on_batt_sec));

  std::vector<std::string> extras;
  if (st.has_output_v) extras.push_back("Saída: " + fmt_double(st.output_v, 1) + " V");
  if (st.has_line_freq) extras.push_back("Freq: " + fmt_double(st.line_freq, 1) + " Hz");
  if (st.has_internal_temp) extras.push_back("Temp: " + fmt_double(st.internal_temp, 1) + " °C");
  if (extras.empty()) {
    set_row_val(row_extra_sensors_, "Não reportados por este modelo");
  } else {
    std::string joined;
    for (size_t i = 0; i < extras.size(); ++i) {
      if (i > 0) joined += "  •  ";
      joined += extras[i];
    }
    set_row_val(row_extra_sensors_, joined);
  }
}

void MainWindow::update_charts_view() {
  guint sel = gtk_drop_down_get_selected(chart_range_dd_);
  std::time_t span_sec = 300;
  if (sel == 1) span_sec = 3600;
  else if (sel == 2) span_sec = 6 * 3600;
  else if (sel == 3) span_sec = 24 * 3600;

  std::time_t since = std::time(nullptr) - span_sec;
  auto samples = storage_.get_samples_since(since, 300);

  std::vector<ChartPoint> pts_v, pts_w, pts_bp, pts_bv;
  pts_v.reserve(samples.size());
  pts_w.reserve(samples.size());
  pts_bp.reserve(samples.size());
  pts_bv.reserve(samples.size());

  for (const auto& s : samples) {
    pts_v.push_back({s.timestamp, s.line_v});
    pts_w.push_back({s.timestamp, s.load_watts});
    pts_bp.push_back({s.timestamp, s.batt_charge});
    pts_bv.push_back({s.timestamp, s.batt_v});
  }

  // Voltage thresholds from UPS
  std::vector<ChartThreshold> v_th;
  if (last_status_.lo_trans_v > 0.0) {
    v_th.push_back({last_status_.lo_trans_v,
                    "Subtensão (" + fmt_double(last_status_.lo_trans_v, 0) + "V)",
                    0.85, 0.30, 0.25});
  }
  if (last_status_.hi_trans_v > 0.0) {
    v_th.push_back({last_status_.hi_trans_v,
                    "Sobretensão (" + fmt_double(last_status_.hi_trans_v, 0) + "V)",
                    0.85, 0.30, 0.25});
  }
  if (last_status_.nom_in_v > 0.0) {
    v_th.push_back({last_status_.nom_in_v,
                    "Nominal (" + fmt_double(last_status_.nom_in_v, 0) + "V)",
                    0.35, 0.65, 0.35});
  }
  chart_voltage_->set_thresholds(std::move(v_th));
  chart_voltage_->set_y_bounds(0.0, 250.0, true);
  chart_voltage_->set_data(std::move(pts_v));

  std::vector<ChartThreshold> w_th;
  if (last_status_.nom_power_w > 0.0) {
    w_th.push_back({last_status_.nom_power_w * 0.8,
                    "80% Carga (" + fmt_double(last_status_.nom_power_w * 0.8, 0) + "W)",
                    0.90, 0.60, 0.10});
    chart_watts_->set_y_bounds(0.0, last_status_.nom_power_w, false);
  } else {
    chart_watts_->set_y_bounds(0.0, 1000.0, true);
  }
  chart_watts_->set_thresholds(std::move(w_th));
  chart_watts_->set_data(std::move(pts_w));

  std::vector<ChartThreshold> bv_th;
  if (last_status_.nom_batt_v > 0.0) {
    bv_th.push_back({last_status_.nom_batt_v,
                     "Nominal (" + fmt_double(last_status_.nom_batt_v, 0) + "V)",
                     0.85, 0.55, 0.10});
  }
  chart_batt_v_->set_thresholds(std::move(bv_th));
  chart_batt_v_->set_y_bounds(0.0, 32.0, true);
  chart_batt_v_->set_data(std::move(pts_bv));

  chart_batt_pct_->set_data(std::move(pts_bp));
}

void MainWindow::update_events_view() {
  guint sel = gtk_drop_down_get_selected(events_period_dd_);
  std::time_t now = std::time(nullptr);
  std::time_t cutoff = 0;
  if (sel == 0) cutoff = now - 7 * 86400;
  else if (sel == 1) cutoff = now - 28 * 86400;

  int cnt_pf = 0;
  int cnt_comm = 0;
  int cnt_st = 0;

  // Populate black-box sudden-drop anomalies from SQLite
  last_anomalies_ = storage_.get_anomalies_since(cutoff, 100);
  clear_listbox_rows(anomalies_listbox_);
  if (last_anomalies_.empty()) {
    AdwActionRow* row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(
        ADW_PREFERENCES_ROW(row),
        "Nenhuma queda brusca ou anomalia registrada neste período");
    adw_action_row_set_subtitle(
        row,
        ("Monitorando a cada " + std::to_string(settings_.poll_interval_sec) +
         " s • Limiar AC: -" + fmt_double(settings_.line_v_drop_threshold, 1) +
         " V • Limiar Bateria: -" + fmt_double(settings_.batt_v_drop_threshold, 1) + " V")
            .c_str());
    GtkWidget* icon = gtk_image_new_from_icon_name("emblem-ok-symbolic");
    adw_action_row_add_prefix(row, icon);
    gtk_list_box_append(anomalies_listbox_, GTK_WIDGET(row));
  } else {
    for (const auto& a : last_anomalies_) {
      std::tm tm_val {};
      localtime_r(&a.timestamp, &tm_val);
      char ts_buf[32];
      std::strftime(ts_buf, sizeof(ts_buf), "%Y-%m-%d %H:%M:%S", &tm_val);

      AdwActionRow* row = ADW_ACTION_ROW(adw_action_row_new());
      adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),
                                    (std::string(ts_buf) + " — " + a.title).c_str());
      adw_action_row_set_subtitle(row, a.detail.c_str());
      const char* icon_name = (a.severity == "critical") ? "dialog-error-symbolic"
                                                         : "dialog-warning-symbolic";
      GtkWidget* icon = gtk_image_new_from_icon_name(icon_name);
      adw_action_row_add_prefix(row, icon);
      gtk_list_box_append(anomalies_listbox_, GTK_WIDGET(row));
    }
  }

  clear_listbox_rows(events_listbox_);
  int shown = 0;

  for (const auto& ev : last_events_) {
    if (cutoff > 0 && ev.timestamp < cutoff) continue;

    if (ev.category == EventCategory::PowerFailure) ++cnt_pf;
    else if (ev.category == EventCategory::CommLost) ++cnt_comm;
    else if (ev.category == EventCategory::SelfTest) ++cnt_st;

    if (shown < 120) {
      AdwActionRow* row = ADW_ACTION_ROW(adw_action_row_new());
      adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), ev.message_pt.c_str());
      adw_action_row_set_subtitle(row, ev.timestamp_str.c_str());

      const char* icon_name = "dialog-information-symbolic";
      if (ev.category == EventCategory::PowerFailure ||
          ev.category == EventCategory::LowBattery) {
        icon_name = "dialog-error-symbolic";
      } else if (ev.category == EventCategory::CommLost) {
        icon_name = "dialog-warning-symbolic";
      } else if (ev.category == EventCategory::PowerRestored ||
                 ev.category == EventCategory::CommRestored) {
        icon_name = "emblem-ok-symbolic";
      }
      GtkWidget* icon = gtk_image_new_from_icon_name(icon_name);
      adw_action_row_add_prefix(row, icon);
      gtk_list_box_append(events_listbox_, GTK_WIDGET(row));
      ++shown;
    }
  }

  if (shown == 0) {
    AdwActionRow* row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),
                                  "Nenhum evento registrado neste período");
    adw_action_row_set_subtitle(row, "Arquivo verificado: /var/log/apcupsd.events");
    gtk_list_box_append(events_listbox_, GTK_WIDGET(row));
  }

  gtk_label_set_text(ev_power_fail_lbl_, std::to_string(cnt_pf).c_str());
  gtk_label_set_text(ev_comm_lost_lbl_, std::to_string(cnt_comm).c_str());
  gtk_label_set_text(ev_selftest_lbl_, std::to_string(cnt_st).c_str());
  gtk_label_set_text(ev_onbatt_time_lbl_,
                     fmt_duration_sec(last_status_.cum_on_batt_sec).c_str());

  set_status_color_class(GTK_WIDGET(ev_power_fail_lbl_),
                         cnt_pf > 0 ? "status-warn" : "status-ok");
  set_status_color_class(GTK_WIDGET(ev_comm_lost_lbl_),
                         cnt_comm > 0 ? "status-warn" : "status-ok");
}

void MainWindow::update_energy_view() {
  guint sel = gtk_drop_down_get_selected(energy_period_dd_);
  std::time_t now = std::time(nullptr);
  std::time_t since = now - 30 * 86400;
  if (sel == 0) since = now - 86400;
  else if (sel == 1) since = now - 7 * 86400;

  auto sum = storage_.compute_energy_since(since, settings_.kwh_cost_brl,
                                           settings_.co2_grams_per_kwh);

  gtk_label_set_text(en_kwh_val_, (fmt_double(sum.total_kwh, 3) + " kWh").c_str());
  gtk_label_set_text(en_cost_val_, ("R$ " + fmt_double(sum.total_cost, 2)).c_str());
  if (sum.total_co2_grams >= 1000.0) {
    gtk_label_set_text(en_co2_val_, (fmt_double(sum.total_co2_grams / 1000.0, 2) + " kg").c_str());
  } else {
    gtk_label_set_text(en_co2_val_, (fmt_double(sum.total_co2_grams, 0) + " g").c_str());
  }
  gtk_label_set_text(en_avg_w_val_, (fmt_double(sum.avg_watts, 0) + " / " +
                                     fmt_double(sum.peak_watts, 0) + " W")
                                        .c_str());

  auto set_row_val = [](AdwActionRow* row, const std::string& val) {
    auto* lbl = static_cast<GtkLabel*>(g_object_get_data(G_OBJECT(row), "val-label"));
    if (lbl) gtk_label_set_text(lbl, val.c_str());
  };

  double month_kwh = (last_status_.load_watts * 24.0 * 30.0) / 1000.0;
  double month_cost = month_kwh * settings_.kwh_cost_brl;
  set_row_val(en_proj_month_row_,
              fmt_double(month_kwh, 1) + " kWh  •  R$ " + fmt_double(month_cost, 2));

  double lamp_hours = (sum.total_kwh * 1000.0) / 10.0;  // 10W LED bulb
  set_row_val(en_equiv_lamp_row_, fmt_double(lamp_hours, 1) + " horas");

  double car_km = sum.total_co2_grams / 120.0;
  set_row_val(en_equiv_car_row_, fmt_double(car_km, 2) + " km");

  set_row_val(en_tracked_row_, fmt_double(sum.tracked_hours, 2) + " h (" +
                                   std::to_string(sum.sample_count) + " amostras)");
}

void MainWindow::update_maintenance_view() {
  const auto& st = last_status_;
  populate_diagnostics_box(maint_diag_box_, ApcupsdClient::analyze_health(st, last_events_));

  auto set_row_val = [](AdwActionRow* row, const std::string& val) {
    auto* lbl = static_cast<GtkLabel*>(g_object_get_data(G_OBJECT(row), "val-label"));
    if (lbl) gtk_label_set_text(lbl, val.c_str());
  };

  if (!st.connected) {
    set_row_val(m_sense_row_, "—");
    set_row_val(m_voltage_window_row_, "—");
    set_row_val(m_alarm_row_, "—");
    set_row_val(m_shutdown_row_, "—");
    set_row_val(m_battdate_row_, "—");
    return;
  }

  set_row_val(m_sense_row_, ApcupsdClient::translate_sense(st.sense_raw));
  set_row_val(m_voltage_window_row_, fmt_double(st.lo_trans_v, 0) + " V  a  " +
                                         fmt_double(st.hi_trans_v, 0) + " V");
  set_row_val(m_alarm_row_, st.alarm_del_raw.empty() ? "—" : st.alarm_del_raw);
  set_row_val(m_shutdown_row_, fmt_double(st.min_batt_chg_pct, 0) + "% ou " +
                                   fmt_double(st.min_time_left_min, 0) + " min");
  set_row_val(m_battdate_row_, st.batt_date.empty() ? "Não informada" : st.batt_date);
}

void MainWindow::update_technical_view() {
  clear_listbox_rows(tech_listbox_);

  if (!last_status_.connected) {
    AdwActionRow* row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "Sem dados técnicos");
    adw_action_row_set_subtitle(row, last_status_.error_message.c_str());
    gtk_list_box_append(tech_listbox_, GTK_WIDGET(row));
    return;
  }

  for (const auto& [k, v] : last_status_.raw_fields) {
    AdwActionRow* row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), k.c_str());
    adw_action_row_set_subtitle(row, ApcupsdClient::field_description_pt(k).c_str());
    GtkWidget* val = gtk_label_new(v.c_str());
    gtk_widget_add_css_class(val, "mono-value");
    gtk_label_set_selectable(GTK_LABEL(val), TRUE);
    adw_action_row_add_suffix(row, val);
    gtk_list_box_append(tech_listbox_, GTK_WIDGET(row));
  }
}

void MainWindow::show_toast(const std::string& msg) {
  AdwToast* toast = adw_toast_new(msg.c_str());
  adw_toast_set_timeout(toast, 3);
  adw_toast_overlay_add_toast(toast_overlay_, toast);
}

std::string MainWindow::build_diagnostic_report() const {
  std::ostringstream oss;
  oss << "=== Relatório de Diagnóstico — Monitor de No-Break APC ===\n";
  if (!last_status_.connected) {
    oss << "Status: DESCONECTADO (" << last_status_.error_message << ")\n";
    return oss.str();
  }
  oss << "Modelo: " << last_status_.model << "\n"
      << "Status: " << last_status_.status_raw << " ("
      << ApcupsdClient::translate_status(last_status_) << ")\n"
      << "Tensão AC: " << last_status_.line_v << " V (faixa " << last_status_.lo_trans_v
      << "–" << last_status_.hi_trans_v << " V)\n"
      << "Carga: " << last_status_.load_pct << "% (" << last_status_.load_watts << " W / "
      << last_status_.nom_power_w << " W)\n"
      << "Bateria: " << last_status_.batt_charge_pct << "% • " << last_status_.batt_v
      << " V (nominal " << last_status_.nom_batt_v << " V) • Autonomia: "
      << last_status_.time_left_min << " min\n"
      << "Data da Bateria: " << last_status_.batt_date << "\n\n"
      << "--- Achados do Diagnóstico ---\n";
  for (const auto& f : ApcupsdClient::analyze_health(last_status_, last_events_)) {
    oss << "- " << f.title << ": " << f.detail << "\n";
  }
  if (!last_anomalies_.empty()) {
    oss << "\n--- Quedas Bruscas / Caixa-Preta (últimos eventos) ---\n";
    int n = 0;
    for (const auto& a : last_anomalies_) {
      if (++n > 15) break;
      std::tm tm_val {};
      localtime_r(&a.timestamp, &tm_val);
      char ts_buf[32];
      std::strftime(ts_buf, sizeof(ts_buf), "%Y-%m-%d %H:%M:%S", &tm_val);
      oss << "[" << ts_buf << "] " << a.title << " — " << a.detail << "\n";
    }
  }
  oss << "\n--- Campos Brutos apcupsd ---\n";
  for (const auto& [k, v] : last_status_.raw_fields) {
    oss << k << " : " << v << "\n";
  }
  return oss.str();
}

void MainWindow::on_sidebar_row_selected(GtkListBox* /*box*/, GtkListBoxRow* row,
                                         gpointer user_data) {
  if (!row) return;
  auto* self = static_cast<MainWindow*>(user_data);
  const char* page = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "page-name"));
  const char* title = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "page-title"));
  if (page) {
    gtk_stack_set_visible_child_name(self->stack_, page);
  }
  if (title) {
    adw_navigation_page_set_title(self->content_page_, title);
    auto* lbl = static_cast<GtkLabel*>(
        g_object_get_data(G_OBJECT(self->window_), "content-title-label"));
    if (lbl) gtk_label_set_text(lbl, title);
  }
}

void MainWindow::on_chart_range_changed(GtkDropDown* /*dd*/, GParamSpec* /*pspec*/,
                                        gpointer user_data) {
  static_cast<MainWindow*>(user_data)->update_charts_view();
}

void MainWindow::on_events_filter_changed(GtkDropDown* /*dd*/, GParamSpec* /*pspec*/,
                                          gpointer user_data) {
  static_cast<MainWindow*>(user_data)->update_events_view();
}

void MainWindow::on_energy_period_changed(GtkDropDown* /*dd*/, GParamSpec* /*pspec*/,
                                          gpointer user_data) {
  static_cast<MainWindow*>(user_data)->update_energy_view();
}

void MainWindow::on_save_energy_settings(GtkButton* /*btn*/, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  self->settings_.kwh_cost_brl = adw_spin_row_get_value(self->spin_kwh_cost_);
  self->settings_.co2_grams_per_kwh = adw_spin_row_get_value(self->spin_co2_factor_);
  self->storage_.save_settings(self->settings_);
  self->update_status_view();
  self->update_energy_view();
  self->show_toast("Tarifa e fator de emissão salvos!");
}

void MainWindow::on_save_connection_settings(GtkButton* /*btn*/, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  std::string host = gtk_editable_get_text(GTK_EDITABLE(self->entry_host_));
  if (host.empty()) host = "127.0.0.1";
  self->settings_.host = host;
  self->settings_.port = static_cast<int>(adw_spin_row_get_value(self->spin_port_));
  self->settings_.poll_interval_sec = static_cast<int>(adw_spin_row_get_value(self->spin_poll_));
  self->settings_.notifications_enabled = adw_switch_row_get_active(self->switch_notify_);
  self->settings_.close_to_tray = adw_switch_row_get_active(self->switch_close_tray_);
  self->settings_.drop_detector_enabled = adw_switch_row_get_active(self->switch_drop_detector_);
  self->settings_.line_v_drop_threshold = adw_spin_row_get_value(self->spin_line_v_drop_);
  self->settings_.batt_v_drop_threshold = adw_spin_row_get_value(self->spin_batt_v_drop_);
  set_autostart_enabled(adw_switch_row_get_active(self->switch_autostart_));

  self->storage_.save_settings(self->settings_);
  self->client_.set_endpoint(self->settings_.host, self->settings_.port);
  self->schedule_poll();
  self->trigger_poll_async();
  self->show_toast("Configurações aplicadas!");
}

void MainWindow::on_clear_anomalies(GtkButton* /*btn*/, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  self->storage_.clear_anomalies();
  self->update_events_view();
  self->show_toast("Registros de queda brusca limpos!");
}

void MainWindow::on_copy_report(GtkButton* /*btn*/, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  std::string report = self->build_diagnostic_report();
  GdkClipboard* clip = gdk_display_get_clipboard(gdk_display_get_default());
  gdk_clipboard_set_text(clip, report.c_str());
  self->show_toast("Relatório de diagnóstico copiado para a área de transferência!");
}

void MainWindow::on_refresh_now(GtkButton* /*btn*/, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  self->trigger_poll_async();
  self->show_toast("Atualizando dados do no-break...");
}

void MainWindow::on_mute_toggled(GtkToggleButton* btn, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  if (self->syncing_notify_ui_) return;
  bool muted = gtk_toggle_button_get_active(btn);
  self->set_notifications_enabled(!muted, true);
}

void MainWindow::on_notify_switch_changed(GObject* /*obj*/, GParamSpec* /*pspec*/,
                                          gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  if (self->syncing_notify_ui_) return;
  bool enabled = adw_switch_row_get_active(self->switch_notify_);
  self->set_notifications_enabled(enabled, true);
}

void MainWindow::on_open_apctest_terminal(GtkButton* /*btn*/, gpointer user_data) {
  auto* self = static_cast<MainWindow*>(user_data);
  // Launch gnome-terminal (or x-terminal-emulator) running safe stop -> apctest -> start cycle
  const char* script =
      "echo '=== Assistente apctest (APC UPS) ==='; "
      "echo 'Parando o serviço apcupsd temporariamente para liberar a porta USB...'; "
      "sudo systemctl stop apcupsd && sudo apctest; "
      "echo 'Reiniciando o serviço apcupsd...'; "
      "sudo systemctl start apcupsd; "
      "echo 'Concluído! Pressione Enter para fechar.'; read -r _";

  std::vector<std::vector<const char*>> cmds = {
      {"gnome-terminal", "--", "bash", "-c", script, nullptr},
      {"x-terminal-emulator", "-e", "bash", "-c", script, nullptr},
  };

  bool launched = false;
  for (auto& argv : cmds) {
    GError* err = nullptr;
    if (g_spawn_async(nullptr, const_cast<char**>(argv.data()), nullptr,
                      G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, &err)) {
      launched = true;
      break;
    }
    if (err) g_error_free(err);
  }

  if (launched) {
    self->show_toast("Terminal aberto com o assistente apctest!");
  } else {
    self->show_toast(
        "Execute no terminal: sudo systemctl stop apcupsd && sudo apctest && sudo systemctl start apcupsd");
  }
}

}  // namespace apc
