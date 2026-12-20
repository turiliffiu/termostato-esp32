#!/usr/bin/env bash
# Attiva ESP-IDF con ambiente Python dedicato (env/) dentro il progetto.
# Uso:  source activate-idf.sh
PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export IDF_TOOLS_PATH="$HOME/esp/tools"
export IDF_PYTHON_ENV_PATH="$PROJECT_DIR/env"
. "$HOME/esp/esp-idf/export.sh"
export GH_CONFIG_DIR="$PROJECT_DIR/env/gh-config"
