#pragma once

#include <gio/gio.h>

#include <functional>
#include <string>

#include "apcupsd_client.hpp"

namespace apc {

struct TrayCallbacks {
  std::function<void()> on_toggle_window;
  std::function<void(const std::string& page)> on_open_page;
  std::function<void()> on_refresh;
  std::function<void()> on_toggle_mute;
  std::function<void()> on_quit;
};

class TrayIcon {
 public:
  explicit TrayIcon(TrayCallbacks callbacks);
  ~TrayIcon();

  TrayIcon(const TrayIcon&) = delete;
  TrayIcon& operator=(const TrayIcon&) = delete;

  bool start();
  void stop();
  void update(const UpsStatus& st, bool has_warning);
  void set_notifications_muted(bool muted);

 private:
  void register_with_watcher();
  void emit_sni_updates();
  void emit_menu_updated();

  GVariant* build_menu_layout() const;
  GVariant* build_tooltip_variant() const;

  static void on_watcher_appeared(GDBusConnection* conn, const gchar* name,
                                  const gchar* name_owner, gpointer user_data);

  static void sni_method_call(GDBusConnection* conn, const gchar* sender,
                              const gchar* object_path, const gchar* interface_name,
                              const gchar* method_name, GVariant* parameters,
                              GDBusMethodInvocation* invocation, gpointer user_data);
  static GVariant* sni_get_property(GDBusConnection* conn, const gchar* sender,
                                    const gchar* object_path, const gchar* interface_name,
                                    const gchar* property_name, GError** error,
                                    gpointer user_data);

  static void menu_method_call(GDBusConnection* conn, const gchar* sender,
                               const gchar* object_path, const gchar* interface_name,
                               const gchar* method_name, GVariant* parameters,
                               GDBusMethodInvocation* invocation, gpointer user_data);
  static GVariant* menu_get_property(GDBusConnection* conn, const gchar* sender,
                                     const gchar* object_path, const gchar* interface_name,
                                     const gchar* property_name, GError** error,
                                     gpointer user_data);

  TrayCallbacks callbacks_;
  GDBusConnection* conn_ = nullptr;
  GDBusNodeInfo* sni_introspection_ = nullptr;
  GDBusNodeInfo* menu_introspection_ = nullptr;
  guint sni_reg_id_ = 0;
  guint menu_reg_id_ = 0;
  guint watcher_watch_id_ = 0;

  std::string icon_theme_path_;
  std::string icon_name_ = "battery-good-symbolic";
  std::string status_str_ = "Active";
  std::string tray_label_;
  std::string tooltip_title_ = "Monitor de No-Break APC";
  std::string tooltip_body_ = "Conectando ao apcupsd...";

  std::string menu_header_ = "Monitor de No-Break APC";
  std::string menu_line1_ = "Aguardando leitura...";
  std::string menu_line2_ = "";

  bool notifications_muted_ = false;
  guint32 menu_revision_ = 1;
};

}  // namespace apc
