project('apc-ups-monitor', 'cpp',
  version: '1.0.0',
  default_options: [
    'cpp_std=c++20',
    'warning_level=2',
    'optimization=2',
  ]
)

gtk4_dep = dependency('gtk4', version: '>= 4.10')
adw_dep = dependency('libadwaita-1', version: '>= 1.4')
sqlite_dep = dependency('sqlite3')
thread_dep = dependency('threads')

sources = files(
  'src/main.cpp',
  'src/apcupsd_client.cpp',
  'src/storage.cpp',
  'src/chart_widget.cpp',
  'src/tray_icon.cpp',
  'src/main_window.cpp',
)

executable('apc-ups-monitor',
  sources,
  dependencies: [gtk4_dep, adw_dep, sqlite_dep, thread_dep],
  install: true,
)

install_data('data/style.css',
  install_dir: get_option('datadir') / 'apc-ups-monitor',
)
