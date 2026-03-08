#!/bin/bash
set -euo pipefail

# KaiwaLens Docker Entrypoint
#
# Default command: miniapp_server (with --log-dir and --config if volumes are present)
#
# Usage examples:
#   docker compose up                          → starts miniapp_server
#   docker compose run web update              → runs kaiwa_cli --update (all dicts)
#   docker compose run web update JMDICT       → runs kaiwa_cli --update --dict=JMDICT
#   docker compose run web update JMDICT force → runs kaiwa_cli --update --dict=JMDICT --force
#   docker compose run web kaiwa_cli --help    → runs kaiwa_cli directly

CONFIG_DIR="/opt/kaiwa/config"
LOG_DIR="/opt/kaiwa/log"
BIN_DIR="/opt/kaiwa/bin"

# Use mounted config if available, otherwise fall back to baked-in default
if [ -f "$CONFIG_DIR/config.yml" ]; then
  CONFIG_PATH="$CONFIG_DIR/config.yml"
else
  CONFIG_PATH="$BIN_DIR/config.yml"
fi

case "${1:-miniapp_server}" in
  miniapp_server)
    shift || true
    EXTRA_ARGS=()

    # Pass --config pointing to the resolved config file
    EXTRA_ARGS+=(--config "$CONFIG_PATH")

    # Enable file logging if the log directory is mounted
    if [ -d "$LOG_DIR" ]; then
      EXTRA_ARGS+=(--log-dir "$LOG_DIR")
    fi

    exec miniapp_server "${EXTRA_ARGS[@]}" "$@"
    ;;

  update)
    # Shorthand: docker compose run web update [DICT_NAME] [force]
    shift
    CLI_ARGS=(--config "$CONFIG_PATH" --update)

    if [ -n "${1:-}" ] && [ "$1" != "force" ]; then
      CLI_ARGS+=(--dict="$1")
      shift
    fi

    if [ "${1:-}" = "force" ]; then
      CLI_ARGS+=(--force)
      shift
    fi

    echo "Running: kaiwa_cli ${CLI_ARGS[*]}"
    exec kaiwa_cli "${CLI_ARGS[@]}"
    ;;

  kaiwa_cli)
    # Pass-through: docker compose run web kaiwa_cli <args...>
    shift
    exec kaiwa_cli --config "$CONFIG_PATH" "$@"
    ;;

  *)
    # Arbitrary command (e.g. bash, sh)
    exec "$@"
    ;;
esac
