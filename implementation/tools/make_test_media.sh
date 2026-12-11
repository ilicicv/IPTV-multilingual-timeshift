#!/usr/bin/env bash
# Test media for the receiver and the simulated headend (07-test-spec.md section 1).
# Clear source TS: H.264 with GOP 1 s (keyframes carry random_access_indicator),
# on-screen time code, AAC tones (eng 440 Hz, srp 880 Hz), PIDs: video 256,
# audio 257 (eng) and 258 (srp), as ffmpeg's mpegts muxer assigns them.
#
# Usage: make_test_media.sh OUT.ts [seconds=60] [WxH=1920x1080] [langs=eng,srp|none]
#   langs=none: one audio stream (440 Hz) without a language tag (service S3).
# Records the ffmpeg command and the SHA-256 checksum next to OUT.ts (OUT.ts.txt).
set -euo pipefail
out=$1
secs=${2:-60}
size=${3:-1920x1080}
langs=${4:-eng,srp}

inputs=(-f lavfi -i "testsrc2=size=${size}:rate=30")
maps=(-map 0:v)
meta=()
if [[ $langs == none ]]; then
  inputs+=(-f lavfi -i "sine=frequency=440:sample_rate=48000")
  maps+=(-map 1:a)
else
  IFS=, read -ra list <<<"$langs"
  i=1
  for l in "${list[@]}"; do
    freq=440
    [[ $i -eq 2 ]] && freq=880
    [[ $i -ge 3 ]] && freq=$((440 * i))
    inputs+=(-f lavfi -i "sine=frequency=${freq}:sample_rate=48000")
    maps+=(-map "${i}:a")
    meta+=("-metadata:s:a:$((i - 1))" "language=${l}")
    i=$((i + 1))
  done
fi

fontsize=$(( ${size#*x} / 12 ))
cmd=(ffmpeg -hide_banner -loglevel error -y "${inputs[@]}" -t "$secs" "${maps[@]}"
  -vf "drawtext=timecode='00\:00\:00\:00':rate=30:fontsize=${fontsize}:fontcolor=white:box=1:boxcolor=black@0.6:x=20:y=20"
  -c:v libx264 -preset veryfast -profile:v high -pix_fmt yuv420p -g 30 -keyint_min 30 -sc_threshold 0
  -b:v 6M -maxrate 8M -bufsize 8M -x264-params repeat-headers=1
  -c:a aac -b:a 128k "${meta[@]}"
  -f mpegts -mpegts_service_id 101 -muxrate 10M "$out")
"${cmd[@]}"
{
  echo "command: ${cmd[*]}"
  echo "sha256: $(sha256sum "$out" | cut -d' ' -f1)"
} >"$out.txt"
