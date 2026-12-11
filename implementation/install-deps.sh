#!/usr/bin/env bash
set -euo pipefail
sudo apt install -y build-essential cmake pkg-config libglib2.0-dev libjson-glib-dev libsoup-3.0-dev \
  libssl-dev libargon2-dev libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-libav gstreamer1.0-gtk3 gstreamer1.0-gl \
  libgtk-3-dev libwebkit2gtk-4.1-dev ffmpeg \
  python3-cryptography python3-argon2 python3-pytest python3-gi gir1.2-webkit2-4.1
