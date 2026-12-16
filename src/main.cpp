#include <adwaita.h>
#include <glib-unix.h>

#include <csignal>
#include <memory>

#include "main_window.hpp"

namespace {

std::unique_ptr<apc::MainWindow> g_main_window;
bool g_app_held = false;

void ensure_window(GtkApplication* app) {
  if (!g_main_window) {
    g_main_window = std::make_unique<apc::MainWindow>(ADW_APPLICATION(app));
    if (!g_app_held) {
      // Keep the application alive when the window is hidden to the system tray
      g_application_hold(G_APPLICATION(app));
      g_app_held = true;
    }
  }
}

void on_activate(GtkApplication* app, gpointer /*user_data*/) {
  ensure_window(app);
  g_main_window->present();
}

int on_command_line(GApplication* app, GApplicationCommandLine* cmdline,
                    gpointer /*user_data*/) {
  GVariantDict* opts = g_application_command_line_get_options_dict(cmdline);
  gboolean start_bg = FALSE;
  g_variant_dict_lookup(opts, "background", "b", &start_bg);

  ensure_window(GTK_APPLICATION(app));
  if (!start_bg) {
    g_main_window->present();
  }
  return 0;
}

void on_quit_action(GSimpleAction* /*action*/, GVariant* /*param*/, gpointer /*user_data*/) {
  if (g_main_window) {
    g_main_window->request_quit();
  }
}

void on_shutdown(GApplication* app, gpointer /*user_data*/) {
  if (g_app_held) {
    g_application_release(app);
    g_app_held = false;
  }
  g_main_window.reset();
}

gboolean on_unix_signal(gpointer /*user_data*/) {
  if (g_main_window) {
    g_main_window->request_quit();
  }
  return G_SOURCE_REMOVE;
}

}  // namespace

int main(int argc, char** argv) {
  AdwApplication* app = adw_application_new(
      "br.com.apc.UpsMonitor",
      static_cast<GApplicationFlags>(G_APPLICATION_HANDLES_COMMAND_LINE));

  const GOptionEntry entries[] = {
      {"background", 'b', G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, nullptr,
       "Iniciar minimizado na bandeja do sistema", nullptr},
      {nullptr, 0, G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE, nullptr, nullptr, nullptr},
  };
  g_application_add_main_option_entries(G_APPLICATION(app), entries);

  GSimpleAction* quit_action = g_simple_action_new("quit", nullptr);
  g_signal_connect(quit_action, "activate", G_CALLBACK(on_quit_action), nullptr);
  g_action_map_add_action(G_ACTION_MAP(app), G_ACTION(quit_action));
  g_object_unref(quit_action);
  const char* quit_accels[] = {"<Primary>q", nullptr};
  gtk_application_set_accels_for_action(GTK_APPLICATION(app), "app.quit", quit_accels);

  g_signal_connect(app, "activate", G_CALLBACK(on_activate), nullptr);
  g_signal_connect(app, "command-line", G_CALLBACK(on_command_line), nullptr);
  g_signal_connect(app, "shutdown", G_CALLBACK(on_shutdown), nullptr);

  g_unix_signal_add(SIGTERM, on_unix_signal, nullptr);
  g_unix_signal_add(SIGINT, on_unix_signal, nullptr);

  int status = g_application_run(G_APPLICATION(app), argc, argv);
  g_object_unref(app);
  return status;
}
