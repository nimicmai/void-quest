#!/bin/sh
here=$(cd "$(dirname "$0")" && pwd)
venv="$here/.venv"
tools="$here/.tools"
packages="UnityPy==1.25.4 numpy==2.5.3 scipy==1.18.1 pyfqmr==0.5.0"

py=$(command -v python3 || command -v python)
if [ -z "$py" ] || ! "$py" -c "import sys; sys.exit(sys.version_info < (3, 8))" 2>/dev/null; then
  echo "python 3 is not installed. get it from your package manager, then run this again."
  exit 1
fi

setup() {
  rm -rf "$venv" "$tools"
  if "$py" -m venv "$tools" && "$tools/bin/python" -m pip install --quiet uv &&
    "$tools/bin/python" -m uv venv --quiet --python 3.13 "$venv" &&
    "$tools/bin/python" -m uv pip install --quiet --python "$venv/bin/python" $packages; then
    return 0
  fi
  echo "uv setup didn't work, trying plain pip with your python instead."
  rm -rf "$venv"
  "$py" -m venv "$venv" || {
    echo "couldn't make a venv. on debian/ubuntu: sudo apt install python3-venv"
    return 1
  }
  "$venv/bin/python" -m pip install --quiet --upgrade pip
  "$venv/bin/python" -m pip install --quiet $packages
}

if [ ! -f "$venv/ready" ]; then
  echo "first run: setting up the converter. this takes a minute or two."
  if ! setup; then
    rm -rf "$venv"
    echo "setup failed. check your internet connection, or send the error above to whoever gave you this."
    exit 1
  fi
  touch "$venv/ready"
fi

if [ $# -eq 0 ]; then
  set -- "$here"/*.plat
fi

count=0
for f in "$@"; do
  case "$f" in
    *.plat) ;;
    *) echo "skipping $f (not a .plat)"; continue ;;
  esac
  [ -f "$f" ] || continue
  echo
  "$venv/bin/python" "$here/plat2qplat.py" "$f" "${f%.plat}.qplat" && count=$((count + 1))
done

if [ $count -eq 0 ]; then
  echo "no .plat files found. run it with .plat files as arguments, or put them next to this script."
  exit 1
fi
echo
echo "done, converted $count. upload the .qplat files with modsbeforefriday > upload files."
