set -eu
for account in mobian _greetd; do
  uid=$(id -u "$account")
  if test -S "/run/user/$uid/bus"; then
    set -- runuser -u "$account" -- env XDG_RUNTIME_DIR="/run/user/$uid" DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$uid/bus"
  else
    set -- runuser -u "$account" -- dbus-run-session --
  fi
  for source in battery ac; do
    key=sleep-inactive-$source-type
    printf '%s %s previous: ' "$account" "$key"
    "$@" gsettings get org.gnome.settings-daemon.plugins.power "$key"
    "$@" gsettings set org.gnome.settings-daemon.plugins.power "$key" nothing
    "$@" gsettings get org.gnome.settings-daemon.plugins.power "$key"
  done
done
