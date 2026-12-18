custom_target(
  'noili3-lock',
  input: ['Cargo.toml', 'Cargo.lock', 'build.rs', 'build.sh', 'resources.qrc',
          'src/main.rs', 'src/auth.rs', 'src/config.rs', 'src/display.rs',
          'src/renderer.rs', 'src/state.rs', 'src/supervisor.rs',
          'src/native.c', 'src/quick.cpp', 'qml/Main.qml', 'qml/Alpine.qml',
          'qml/Panel.qml', 'config/lock.toml', 'assets/alpine.png'],
  output: 'noili3-lock',
  command: [find_program('sh'), '@INPUT3@', cargo, '@INPUT0@',
            meson.current_build_dir() / 'cargo', '@OUTPUT@'],
  install: true,
  install_dir: get_option('bindir'),
  install_mode: 'rwxr-xr-x',
)
# Ship the policy as a sample only. Never replace system PAM or i3 settings.
install_data('config/lock.toml', 'config/i3.conf', 'assets/alpine.png',
             install_dir: get_option('datadir') / 'noili3-lock')
install_data('pam/noili3-lock', install_dir: get_option('datadir') / 'noili3-lock/pam')
