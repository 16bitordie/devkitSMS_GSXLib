#!/bin/sh
# Build all the devkitSMS examples.
#
# The libraries (SMSlib, GSLib) are rebuilt from source first, and the
# examples are linked against those: this avoids the linker errors you
# get when the distributed libraries were built with a different SDCC
# version than yours.
#
# Usage (from the examples/ folder, needs SDCC and GNU make in PATH):
#
#   ./build_all.sh
#
# On Windows it runs fine from a Git Bash / MSYS shell; if your GNU make
# has a different name, set MAKE, e.g.:  MAKE=mingw32-make ./build_all.sh

set -e
cd "$(dirname "$0")"

if [ -z "$MAKE" ]; then
  if command -v make >/dev/null 2>&1; then
    MAKE=make
  elif command -v mingw32-make >/dev/null 2>&1; then
    MAKE=mingw32-make
  else
    echo "error: GNU make not found - install it or set the MAKE variable" >&2
    exit 1
  fi
fi

echo "=== Building the libraries with the local SDCC ==="
( cd ../SMSlib/src && "$MAKE" )
( cd ../PSGlib/src && "$MAKE" )
( cd ../GSLib/src && "$MAKE" )
( cd ../GSXLib/src && "$MAKE" )

# paths relative to each example folder
SMSLIB_LOCAL=../../SMSlib/src/SMSlib.lib
PSGLIB_LOCAL=../../PSGlib/src/PSGlib.lib
GSLIB_LOCAL=../../GSLib/src/GSLib.rel
GSXLIB_LOCAL=../../GSXLib/src

for dir in */; do
  name=${dir%/}
  if [ -f "$dir/Makefile" ]; then
    echo "=== Building example: $name ==="
    ( cd "$dir" && "$MAKE" clean && \
      "$MAKE" SMSLIB_LIB=$SMSLIB_LOCAL PSGLIB_LIB=$PSGLIB_LOCAL GSLIB_REL=$GSLIB_LOCAL GSXLIB_DIR=$GSXLIB_LOCAL )
  fi
  if [ -f "$dir/Makefile.gg" ]; then
    echo "=== Building example: $name (Game Gear) ==="
    # remove the intermediate files only, so the ROM built above survives
    ( cd "$dir" && rm -f *.rel *.ihx && "$MAKE" -f Makefile.gg )
  fi
done

echo "=== All examples built successfully: ==="
ls -l */*.sms */*.gg 2>/dev/null | grep -v "Makefile.gg" || true
