#!/bin/sh
here=$(cd "$(dirname "$0")" && pwd)
venv="$here/.venv"

py=$(command -v python3 || command -v python)
if [ -z "$py" ]; then
  echo "python 3 is not installed. get it from your package manager, then run this again."
  exit 1
fi

if [ ! -x "$venv/bin/python" ]; then
  echo "first run: setting up the converter. this takes a minute."
  "$py" -m venv "$venv" || {
    echo "couldn't make a venv. on debian/ubuntu: sudo apt install python3-venv"
    exit 1
  }
  "$venv/bin/python" -m pip install --quiet --upgrade pip
  "$venv/bin/python" -m pip install --quiet UnityPy numpy pyfqmr scipy || {
    echo "setup failed. check your internet connection and try again."
    rm -rf "$venv"
    exit 1
  }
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
