#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
trap 'status=$?; if [ "$status" -ne 0 ]; then echo; echo "Installation stopped. Your game image was not changed."; fi; echo; read -r -p "Press Return to close..."; exit "$status"' EXIT
if [ ! -f scripts/install_game.py ]; then
  echo "Extract the entire project ZIP before running this file."
  exit 1
fi
echo "MaxPayn3DS - prepare your own copy of the game"
echo "First run downloads tools. No administrator password is needed."
mkdir -p .installer/tools
case "$(uname -m)" in
  arm64) package=uv-aarch64-apple-darwin; checksum=e419bf07533bdbf48795fc793601c834dd79db57a8c49ce8e25cfe3a8639958d ;;
  x86_64) package=uv-x86_64-apple-darwin; checksum=153e03197588204c04fc4c81cc4bafbfa4280222a385e4ee36a87aeec0ae63b4 ;;
  *) echo "Unsupported Mac processor."; exit 1 ;;
esac
if [ ! -x .installer/tools/uv ]; then
  curl --fail --location --retry 2 "https://github.com/astral-sh/uv/releases/download/0.13.10/$package.tar.gz" -o .installer/tools/uv.tar.gz
  printf '%s  %s\n' "$checksum" .installer/tools/uv.tar.gz | shasum -a 256 -c -
  tar -xzf .installer/tools/uv.tar.gz -C .installer/tools --strip-components=1 "$package/uv"
fi
export UV_CACHE_DIR="$PWD/.installer/uv-cache"
export UV_PYTHON_INSTALL_DIR="$PWD/.installer/python-runtimes"
export PYTHONUTF8=1
if [ ! -x .installer/python/bin/python ]; then
  .installer/tools/uv venv --python 3.13 .installer/python
fi
.installer/tools/uv pip install --python .installer/python/bin/python -r installer/requirements.txt
.installer/python/bin/python scripts/install_game.py --root "$PWD" "$@"
