# IPTV-multilingual-timeshift

IPTV receiver with multilingual audio, timeshift and a TV guide, played from a simulated headend over RTSP/RTP with scrambled streams.

## Build

From the `implementation` directory run:

```
./install-deps.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## Run

From the `implementation` directory run, terminal 1:

```
python3 headend/headend.py examples/headend.json
```

Terminal 2:

```
build/rx_receiver --config examples/receiver.json --windowed
```

Key: `0000000000000000`. Exit: `Ctrl+Q`. Without `--windowed` the receiver runs full screen.

## Adding a channel

1. Put the H.264 + AAC TS file in `implementation/media/`, e.g. `implementation/media/svc106.ts`.
2. Add it to `services` in `implementation/examples/headend.json`:

```
{ "service_id": 106, "number": 3, "name": "My Channel", "media": "../media/svc106.ts" }
```

3. Restart the headend.
