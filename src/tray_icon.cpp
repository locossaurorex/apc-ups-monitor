#include "tray_icon.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace apc {

namespace {

std::string fmt_num(double v, int dec = 1) {
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(dec) << v;
  std::string s = oss.str();
  std::replace(s.begin(), s.end(), '.', ',');
  return s;
}

const char* kSniXml = R"XML(
<node>
  <interface name="org.kde.StatusNotifierItem">
    <property name="Category" type="s" access="read"/>
    <property name="Id" type="s" access="read"/>
    <property name="Title" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="WindowId" type="i" access="read"/>
    <property name="IconName" type="s" access="read"/>
    <property name="IconPixmap" type="a(iiay)" access="read"/>
    <property name="IconThemePath" type="s" access="read"/>
    <property name="AttentionIconName" type="s" access="read"/>
    <property name="AttentionIconPixmap" type="a(iiay)" access="read"/>
    <property name="OverlayIconName" type="s" access="read"/>
    <property name="OverlayIconPixmap" type="a(iiay)" access="read"/>
    <property name="ToolTip" type="(sa(iiay)ss)" access="read"/>
    <property name="ItemIsMenu" type="b" access="read"/>
    <property name="Menu" type="o" access="read"/>
    <property name="XAyatanaLabel" type="s" access="read"/>
    <property name="XAyatanaLabelGuide" type="s" access="read"/>
    <method name="ContextMenu">
      <arg name="x" type="i" direction="in"/>
      <arg name="y" type="i" direction="in"/>
    </method>
    <method name="Activate">
      <arg name="x" type="i" direction="in"/>
      <arg name="y" type="i" direction="in"/>
    </method>
    <method name="SecondaryActivate">
      <arg name="x" type="i" direction="in"/>
      <arg name="y" type="i" direction="in"/>
    </method>
    <method name="Scroll">
      <arg name="delta" type="i" direction="in"/>
      <arg name="orientation" type="s" direction="in"/>
    </method>
    <signal name="NewTitle"/>
    <signal name="NewIcon"/>
    <signal name="NewAttentionIcon"/>
    <signal name="NewOverlayIcon"/>
    <signal name="NewToolTip"/>
    <signal name="NewStatus">
      <arg name="status" type="s"/>
    </signal>
    <signal name="XAyatanaNewLabel">
      <arg name="label" type="s"/>
      <arg name="guide" type="s"/>
    </signal>
  </interface>
</node>
)XML";

const char* kDbusMenuXml = R"XML(
<node>
  <interface name="com.canonical.dbusmenu">
    <property name="Version" type="u" access="read"/>
    <property name="TextDirection" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="IconThemePath" type="as" access="read"/>
    <method name="GetLayout">
      <arg name="parentId" type="i" direction="in"/>
      <arg name="recursionDepth" type="i" direction="in"/>
      <arg name="propertyNames" type="as" direction="in"/>
      <arg name="revision" type="u" direction="out"/>
      <arg name="layout" type="(ia{sv}av)" direction="out"/>
    </method>
    <method name="GetGroupProperties">
      <arg name="ids" type="ai" direction="in"/>
      <arg name="propertyNames" type="as" direction="in"/>
      <arg name="properties" type="a(ia{sv})" direction="out"/>
    </method>
    <method name="GetProperty">
      <arg name="id" type="i" direction="in"/>
      <arg name="name" type="s" direction="in"/>
      <arg name="value" type="v" direction="out"/>
    </method>
    <method name="Event">
      <arg name="id" type="i" direction="in"/>
      <arg name="eventId" type="s" direction="in"/>
      <arg name="data" type="v" direction="in"/>
      <arg name="timestamp" type="u" direction="in"/>
    </method>
    <method name="EventGroup">
      <arg name="events" type="a(isvu)" direction="in"/>
      <arg name="idErrors" type="ai" direction="out"/>
    </method>
    <method name="AboutToShow">
      <arg name="id" type="i" direction="in"/>
      <arg name="needUpdate" type="b" direction="out"/>
    </method>
    <method name="AboutToShowGroup">
      <arg name="ids" type="ai" direction="in"/>
      <arg name="updatesNeeded" type="ai" direction="out"/>
      <arg name="idErrors" type="ai" direction="out"/>
    </method>
    <signal name="ItemsPropertiesUpdated">
      <arg name="updatedProps" type="a(ia{sv})"/>
      <arg name="removedProps" type="a(ias)"/>
    </signal>
    <signal name="LayoutUpdated">
      <arg name="revision" type="u"/>
      <arg name="parent" type="i"/>
    </signal>
    <signal name="ItemActivationRequested">
      <arg name="id" type="i"/>
      <arg name="timestamp" type="u"/>
    </signal>
  </interface>
</node>
)XML";

enum MenuId : gint32 {
  kMenuRoot = 0,
  kMenuHeader = 10,
  kMenuLine1 = 11,
  kMenuLine2 = 12,
  kMenuSep1 = 13,
  kMenuToggle = 1,
  kMenuCharts = 2,
  kMenuEvents = 3,
  kMenuRefresh = 4,
  kMenuMute = 5,
  kMenuSep2 = 14,
  kMenuQuit = 99,
};

GVariant* make_menu_item(gint32 id, const std::string& label, bool enabled,
                         bool is_separator = false, const char* icon_name = nullptr,
                         int toggle_state = -1) {
  GVariantBuilder props;
  g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
  if (is_separator) {
    g_variant_builder_add(&props, "{sv}", "type", g_variant_new_string("separator"));
  } else {
    g_variant_builder_add(&props, "{sv}", "label", g_variant_new_string(label.c_str()));
    g_variant_builder_add(&props, "{sv}", "enabled", g_variant_new_boolean(enabled));
    g_variant_builder_add(&props, "{sv}", "visible", g_variant_new_boolean(TRUE));
    if (icon_name && *icon_name) {
      g_variant_builder_add(&props, "{sv}", "icon-name", g_variant_new_string(icon_name));
    }
    if (toggle_state >= 0) {
      g_variant_builder_add(&props, "{sv}", "toggle-type",
                            g_variant_new_string("checkmark"));
      g_variant_builder_add(&props, "{sv}", "toggle-state",
                            g_variant_new_int32(toggle_state ? 1 : 0));
    }
  }

  GVariantBuilder children;
  g_variant_builder_init(&children, G_VARIANT_TYPE("av"));
  return g_variant_new("(ia{sv}av)", id, &props, &children);
}

}  // namespace

TrayIcon::TrayIcon(TrayCallbacks callbacks) : callbacks_(std::move(callbacks)) {
  if (const char* home = std::getenv("HOME"); home && *home) {
    std::filesystem::path p =
        std::filesystem::path(home) / ".local" / "share" / "icons" / "hicolor" / "scalable" /
        "status";
    if (std::filesystem::exists(p)) {
      icon_theme_path_ = p.string();
    }
  }
}

TrayIcon::~TrayIcon() { stop(); }

bool TrayIcon::start() {
  if (conn_) return true;

  GError* err = nullptr;
  conn_ = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &err);
  if (!conn_) {
    if (err) g_error_free(err);
    return false;
  }

  sni_introspection_ = g_dbus_node_info_new_for_xml(kSniXml, &err);
  if (!sni_introspection_) {
    if (err) g_error_free(err);
    stop();
    return false;
  }

  menu_introspection_ = g_dbus_node_info_new_for_xml(kDbusMenuXml, &err);
  if (!menu_introspection_) {
    if (err) g_error_free(err);
    stop();
    return false;
  }

  static const GDBusInterfaceVTable sni_vtable = {
      sni_method_call,
      sni_get_property,
      nullptr,
      {nullptr},
  };
  static const GDBusInterfaceVTable menu_vtable = {
      menu_method_call,
      menu_get_property,
      nullptr,
      {nullptr},
  };

  sni_reg_id_ = g_dbus_connection_register_object(
      conn_, "/StatusNotifierItem", sni_introspection_->interfaces[0], &sni_vtable, this,
      nullptr, &err);
  if (sni_reg_id_ == 0) {
    if (err) g_error_free(err);
    stop();
    return false;
  }

  menu_reg_id_ = g_dbus_connection_register_object(
      conn_, "/MenuBar", menu_introspection_->interfaces[0], &menu_vtable, this, nullptr, &err);
  if (menu_reg_id_ == 0) {
    if (err) g_error_free(err);
    stop();
    return false;
  }

  watcher_watch_id_ = g_bus_watch_name_on_connection(
      conn_, "org.kde.StatusNotifierWatcher", G_BUS_NAME_WATCHER_FLAGS_NONE,
      on_watcher_appeared, nullptr, this, nullptr);

  return true;
}

void TrayIcon::stop() {
  if (watcher_watch_id_ != 0) {
    g_bus_unwatch_name(watcher_watch_id_);
    watcher_watch_id_ = 0;
  }
  if (conn_) {
    if (sni_reg_id_ != 0) {
      g_dbus_connection_unregister_object(conn_, sni_reg_id_);
      sni_reg_id_ = 0;
    }
    if (menu_reg_id_ != 0) {
      g_dbus_connection_unregister_object(conn_, menu_reg_id_);
      menu_reg_id_ = 0;
    }
    g_object_unref(conn_);
    conn_ = nullptr;
  }
  if (sni_introspection_) {
    g_dbus_node_info_unref(sni_introspection_);
    sni_introspection_ = nullptr;
  }
  if (menu_introspection_) {
    g_dbus_node_info_unref(menu_introspection_);
    menu_introspection_ = nullptr;
  }
}

void TrayIcon::on_watcher_appeared(GDBusConnection* /*conn*/, const gchar* /*name*/,
                                   const gchar* /*name_owner*/, gpointer user_data) {
  auto* self = static_cast<TrayIcon*>(user_data);
  self->register_with_watcher();
}

void TrayIcon::register_with_watcher() {
  if (!conn_) return;
  const char* unique_name = g_dbus_connection_get_unique_name(conn_);
  if (!unique_name) return;

  g_dbus_connection_call(
      conn_, "org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
      "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem",
      g_variant_new("(s)", unique_name), nullptr, G_DBUS_CALL_FLAGS_NONE, 3000, nullptr,
      nullptr, nullptr);
}

void TrayIcon::update(const UpsStatus& st, bool has_warning) {
  std::string prev_icon = icon_name_;
  std::string prev_status = status_str_;
  std::string prev_label = tray_label_;

  if (!st.connected || st.is_comm_lost()) {
    icon_name_ = "apc-ups-offline";
    status_str_ = "NeedsAttention";
    tray_label_ = "UPS Off";
    tooltip_title_ = "No-Break APC — Desconectado";
    tooltip_body_ = st.connected ? "Comunicação USB perdida com o no-break."
                                 : "Sem conexão com o serviço apcupsd.";
    menu_header_ = "No-Break APC — Sem Comunicação";
    menu_line1_ = st.connected ? "Comunicação USB perdida" : "Serviço apcupsd indisponível";
    menu_line2_ = "Verifique o cabo USB ou o apcupsd";
  } else if (st.is_on_battery()) {
    icon_name_ = "apc-ups-battery";
    status_str_ = "NeedsAttention";
    tray_label_ = "BAT " + fmt_num(st.batt_charge_pct, 0) + "%";
    tooltip_title_ = (st.model.empty() ? "No-Break APC" : st.model) + " — NA BATERIA!";
    tooltip_body_ = "Bateria: " + fmt_num(st.batt_charge_pct, 0) + "% (" +
                    fmt_num(st.batt_v, 1) + " V) • Autonomia: " +
                    fmt_num(st.time_left_min, 1) + " min\nCarga: " +
                    fmt_num(st.load_watts, 0) + " W (" + fmt_num(st.load_pct, 0) + "%)";
    menu_header_ = "⚡ " + (st.model.empty() ? "APC" : st.model) + " — NA BATERIA";
    menu_line1_ = "Bateria: " + fmt_num(st.batt_charge_pct, 0) + "% (" +
                  fmt_num(st.batt_v, 1) + " V) • " + fmt_num(st.time_left_min, 1) + " min";
    menu_line2_ = "Carga: " + fmt_num(st.load_watts, 0) + " W (" +
                  fmt_num(st.load_pct, 0) + "%)";
  } else {
    icon_name_ = has_warning ? "apc-ups-warn" : "apc-ups-online";
    status_str_ = "Active";
    if (st.nom_power_w > 0.0) {
      tray_label_ = fmt_num(st.load_watts, 0) + "W";
    } else {
      tray_label_ = fmt_num(st.batt_charge_pct, 0) + "%";
    }
    tooltip_title_ = (st.model.empty() ? "No-Break APC" : st.model) + " — Energia AC";
    tooltip_body_ = "Rede: " + fmt_num(st.line_v, 1) + " V • Carga: " +
                    fmt_num(st.load_watts, 0) + " W (" + fmt_num(st.load_pct, 0) + "%)\n" +
                    "Bateria: " + fmt_num(st.batt_charge_pct, 0) + "% (" +
                    fmt_num(st.batt_v, 1) + " V) • Autonomia: " +
                    fmt_num(st.time_left_min, 1) + " min";
    menu_header_ = (has_warning ? "⚠ " : "● ") + (st.model.empty() ? "APC" : st.model) +
                   " — Energia AC";
    menu_line1_ = "Rede: " + fmt_num(st.line_v, 1) + " V  •  Carga: " +
                  fmt_num(st.load_watts, 0) + " W (" + fmt_num(st.load_pct, 0) + "%)";
    menu_line2_ = "Bateria: " + fmt_num(st.batt_charge_pct, 0) + "% (" +
                  fmt_num(st.batt_v, 1) + " V)  •  Autonomia: " +
                  fmt_num(st.time_left_min, 1) + " min";
  }

  // Fallback to standard symbolic icon if custom icon wasn't installed yet
  if (icon_theme_path_.empty() ||
      !std::filesystem::exists(std::filesystem::path(icon_theme_path_) / (icon_name_ + ".svg"))) {
    if (icon_name_ == "apc-ups-offline") icon_name_ = "battery-missing-symbolic";
    else if (icon_name_ == "apc-ups-battery") icon_name_ = "battery-caution-symbolic";
    else if (icon_name_ == "apc-ups-warn") icon_name_ = "dialog-warning-symbolic";
    else icon_name_ = "ac-adapter-symbolic";
  }

  ++menu_revision_;
  if (conn_) {
    if (icon_name_ != prev_icon) {
      g_dbus_connection_emit_signal(conn_, nullptr, "/StatusNotifierItem",
                                    "org.kde.StatusNotifierItem", "NewIcon", nullptr, nullptr);
    }
    if (status_str_ != prev_status) {
      g_dbus_connection_emit_signal(conn_, nullptr, "/StatusNotifierItem",
                                    "org.kde.StatusNotifierItem", "NewStatus",
                                    g_variant_new("(s)", status_str_.c_str()), nullptr);
    }
    if (tray_label_ != prev_label) {
      g_dbus_connection_emit_signal(conn_, nullptr, "/StatusNotifierItem",
                                    "org.kde.StatusNotifierItem", "XAyatanaNewLabel",
                                    g_variant_new("(ss)", tray_label_.c_str(), "999W"), nullptr);
    }
    emit_sni_updates();
    emit_menu_updated();
  }
}

void TrayIcon::set_notifications_muted(bool muted) {
  if (notifications_muted_ == muted) return;
  notifications_muted_ = muted;
  ++menu_revision_;
  emit_sni_updates();
  emit_menu_updated();
}

void TrayIcon::emit_sni_updates() {
  if (!conn_) return;
  g_dbus_connection_emit_signal(conn_, nullptr, "/StatusNotifierItem",
                                "org.kde.StatusNotifierItem", "NewToolTip", nullptr, nullptr);
}

void TrayIcon::emit_menu_updated() {
  if (!conn_) return;
  g_dbus_connection_emit_signal(conn_, nullptr, "/MenuBar", "com.canonical.dbusmenu",
                                "LayoutUpdated", g_variant_new("(ui)", menu_revision_, 0),
                                nullptr);
}

GVariant* TrayIcon::build_tooltip_variant() const {
  GVariantBuilder pixmaps;
  g_variant_builder_init(&pixmaps, G_VARIANT_TYPE("a(iiay)"));
  std::string body = tooltip_body_;
  if (notifications_muted_) {
    body += "\n🔕 Notificações silenciadas";
  }
  return g_variant_new("(sa(iiay)ss)", icon_name_.c_str(), &pixmaps, tooltip_title_.c_str(),
                       body.c_str());
}

GVariant* TrayIcon::build_menu_layout() const {
  GVariantBuilder root_props;
  g_variant_builder_init(&root_props, G_VARIANT_TYPE("a{sv}"));
  g_variant_builder_add(&root_props, "{sv}", "children-display",
                        g_variant_new_string("submenu"));

  GVariantBuilder items;
  g_variant_builder_init(&items, G_VARIANT_TYPE("av"));
  auto push = [&](GVariant* item) { g_variant_builder_add(&items, "v", item); };

  push(make_menu_item(kMenuHeader, menu_header_, false));
  push(make_menu_item(kMenuLine1, menu_line1_, false));
  if (!menu_line2_.empty()) {
    push(make_menu_item(kMenuLine2, menu_line2_, false));
  }
  push(make_menu_item(kMenuSep1, "", false, true));
  push(make_menu_item(kMenuToggle, "Abrir / Ocultar Painel", true, false,
                      "window-new-symbolic"));
  push(make_menu_item(kMenuCharts, "Gráficos ao Vivo", true, false,
                      "utilities-system-monitor-symbolic"));
  push(make_menu_item(kMenuEvents, "Performance e Eventos", true, false,
                      "document-open-recent-symbolic"));
  push(make_menu_item(kMenuRefresh, "Atualizar Agora", true, false, "view-refresh-symbolic"));
  push(make_menu_item(kMenuMute, "Silenciar Notificações", true, false,
                      notifications_muted_ ? "notifications-disabled-symbolic"
                                           : "notifications-symbolic",
                      notifications_muted_ ? 1 : 0));
  push(make_menu_item(kMenuSep2, "", false, true));
  push(make_menu_item(kMenuQuit, "Sair do Monitor APC", true, false,
                      "application-exit-symbolic"));

  return g_variant_new("(ia{sv}av)", kMenuRoot, &root_props, &items);
}

void TrayIcon::sni_method_call(GDBusConnection* /*conn*/, const gchar* /*sender*/,
                               const gchar* /*object_path*/, const gchar* /*interface_name*/,
                               const gchar* method_name, GVariant* /*parameters*/,
                               GDBusMethodInvocation* invocation, gpointer user_data) {
  auto* self = static_cast<TrayIcon*>(user_data);
  if (g_strcmp0(method_name, "Activate") == 0 ||
      g_strcmp0(method_name, "SecondaryActivate") == 0) {
    if (self->callbacks_.on_toggle_window) {
      self->callbacks_.on_toggle_window();
    }
  }
  g_dbus_method_invocation_return_value(invocation, nullptr);
}

GVariant* TrayIcon::sni_get_property(GDBusConnection* /*conn*/, const gchar* /*sender*/,
                                     const gchar* /*object_path*/,
                                     const gchar* /*interface_name*/,
                                     const gchar* property_name, GError** /*error*/,
                                     gpointer user_data) {
  auto* self = static_cast<TrayIcon*>(user_data);
  if (g_strcmp0(property_name, "Category") == 0) return g_variant_new_string("Hardware");
  if (g_strcmp0(property_name, "Id") == 0) return g_variant_new_string("apc-ups-monitor");
  if (g_strcmp0(property_name, "Title") == 0) {
    return g_variant_new_string("Monitor de No-Break APC");
  }
  if (g_strcmp0(property_name, "Status") == 0) {
    return g_variant_new_string(self->status_str_.c_str());
  }
  if (g_strcmp0(property_name, "WindowId") == 0) return g_variant_new_int32(0);
  if (g_strcmp0(property_name, "IconName") == 0) {
    return g_variant_new_string(self->icon_name_.c_str());
  }
  if (g_strcmp0(property_name, "IconPixmap") == 0 ||
      g_strcmp0(property_name, "AttentionIconPixmap") == 0 ||
      g_strcmp0(property_name, "OverlayIconPixmap") == 0) {
    GVariantBuilder empty;
    g_variant_builder_init(&empty, G_VARIANT_TYPE("a(iiay)"));
    return g_variant_builder_end(&empty);
  }
  if (g_strcmp0(property_name, "IconThemePath") == 0) {
    return g_variant_new_string(self->icon_theme_path_.c_str());
  }
  if (g_strcmp0(property_name, "AttentionIconName") == 0) {
    return g_variant_new_string(self->icon_name_.c_str());
  }
  if (g_strcmp0(property_name, "OverlayIconName") == 0) return g_variant_new_string("");
  if (g_strcmp0(property_name, "ToolTip") == 0) return self->build_tooltip_variant();
  if (g_strcmp0(property_name, "ItemIsMenu") == 0) return g_variant_new_boolean(FALSE);
  if (g_strcmp0(property_name, "Menu") == 0) return g_variant_new_object_path("/MenuBar");
  if (g_strcmp0(property_name, "XAyatanaLabel") == 0) {
    return g_variant_new_string(self->tray_label_.c_str());
  }
  if (g_strcmp0(property_name, "XAyatanaLabelGuide") == 0) {
    return g_variant_new_string("999W");
  }
  return nullptr;
}

void TrayIcon::menu_method_call(GDBusConnection* /*conn*/, const gchar* /*sender*/,
                                const gchar* /*object_path*/, const gchar* /*interface_name*/,
                                const gchar* method_name, GVariant* parameters,
                                GDBusMethodInvocation* invocation, gpointer user_data) {
  auto* self = static_cast<TrayIcon*>(user_data);

  if (g_strcmp0(method_name, "GetLayout") == 0) {
    GVariant* layout = self->build_menu_layout();
    g_dbus_method_invocation_return_value(
        invocation, g_variant_new("(u@(ia{sv}av))", self->menu_revision_, layout));
    return;
  }

  if (g_strcmp0(method_name, "GetGroupProperties") == 0) {
    GVariantBuilder out;
    g_variant_builder_init(&out, G_VARIANT_TYPE("a(ia{sv})"));
    g_dbus_method_invocation_return_value(invocation, g_variant_new("(a(ia{sv}))", &out));
    return;
  }

  if (g_strcmp0(method_name, "GetProperty") == 0) {
    g_dbus_method_invocation_return_value(
        invocation, g_variant_new("(v)", g_variant_new_string("")));
    return;
  }

  if (g_strcmp0(method_name, "AboutToShow") == 0) {
    g_dbus_method_invocation_return_value(invocation, g_variant_new("(b)", TRUE));
    return;
  }

  if (g_strcmp0(method_name, "AboutToShowGroup") == 0) {
    GVariantBuilder u, e;
    g_variant_builder_init(&u, G_VARIANT_TYPE("ai"));
    g_variant_builder_init(&e, G_VARIANT_TYPE("ai"));
    g_dbus_method_invocation_return_value(invocation, g_variant_new("(aiai)", &u, &e));
    return;
  }

  if (g_strcmp0(method_name, "Event") == 0) {
    gint32 id = 0;
    const gchar* event_id = nullptr;
    GVariant* data = nullptr;
    guint32 ts = 0;
    g_variant_get(parameters, "(isvu)", &id, &event_id, &data, &ts);
    if (data) g_variant_unref(data);

    if (event_id && g_strcmp0(event_id, "clicked") == 0) {
      switch (id) {
        case kMenuToggle:
          if (self->callbacks_.on_toggle_window) self->callbacks_.on_toggle_window();
          break;
        case kMenuCharts:
          if (self->callbacks_.on_open_page) self->callbacks_.on_open_page("charts");
          break;
        case kMenuEvents:
          if (self->callbacks_.on_open_page) self->callbacks_.on_open_page("events");
          break;
        case kMenuRefresh:
          if (self->callbacks_.on_refresh) self->callbacks_.on_refresh();
          break;
        case kMenuMute:
          if (self->callbacks_.on_toggle_mute) self->callbacks_.on_toggle_mute();
          break;
        case kMenuQuit:
          if (self->callbacks_.on_quit) self->callbacks_.on_quit();
          break;
        default:
          break;
      }
    }
    g_dbus_method_invocation_return_value(invocation, nullptr);
    return;
  }

  if (g_strcmp0(method_name, "EventGroup") == 0) {
    GVariantBuilder errs;
    g_variant_builder_init(&errs, G_VARIANT_TYPE("ai"));
    g_dbus_method_invocation_return_value(invocation, g_variant_new("(ai)", &errs));
    return;
  }

  g_dbus_method_invocation_return_value(invocation, nullptr);
}

GVariant* TrayIcon::menu_get_property(GDBusConnection* /*conn*/, const gchar* /*sender*/,
                                      const gchar* /*object_path*/,
                                      const gchar* /*interface_name*/,
                                      const gchar* property_name, GError** /*error*/,
                                      gpointer user_data) {
  auto* self = static_cast<TrayIcon*>(user_data);
  if (g_strcmp0(property_name, "Version") == 0) return g_variant_new_uint32(3);
  if (g_strcmp0(property_name, "TextDirection") == 0) return g_variant_new_string("ltr");
  if (g_strcmp0(property_name, "Status") == 0) return g_variant_new_string("normal");
  if (g_strcmp0(property_name, "IconThemePath") == 0) {
    GVariantBuilder arr;
    g_variant_builder_init(&arr, G_VARIANT_TYPE("as"));
    if (!self->icon_theme_path_.empty()) {
      g_variant_builder_add(&arr, "s", self->icon_theme_path_.c_str());
    }
    return g_variant_builder_end(&arr);
  }
  return nullptr;
}

}  // namespace apc
