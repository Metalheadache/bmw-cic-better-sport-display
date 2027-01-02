# Two diagnostic routes in one service

**Development only.** The 0.3.2 dashboard uses the original CFW service and a [separate companion](transport.md) for native recovery. The [optional one-shot test](mtp03.md) checks engine identification and RPM separately. The service described here is a source patch for developers. No installer applies it.

## How requests reach the car

[CFW 0.12.7](https://github.com/josemalm32/cic-plugin-framework/tree/04f5e782d31370ae34793741cfe1baa986d2d863) continues to own the client protocol, queue, foreground priority, pacing, cache, per-client measurement blocks and group identification. One worker chooses a route between jobs. It finishes a sequence on the same route and never replays a failed step on a different transport. The service preserves CFW's request policy for its other clients. Sport Display never initiates fault clearing.

| Mode | Behaviour |
|---|---|
| `auto` | Start on stock MOST-over-IP. If the stock listener fails, allow for cold start and retry. A reported network-off state suppresses fallback. Persistent engine silence or recurring session loss can also trigger a native trial. |
| `standard` | Use the original socket transport and tester search exclusively. |
| `native` | Open the QNX mtp03 channels and require an engine identity. No socket transport is attempted. |

The native adapter handles GMTP and MOIP framing, heartbeat acknowledgements, registered testers, remote device addressing and negative or delayed responses. A valid KWP or UDS engine identity allows a trial. Only an actual measurement response with a payload confirms the route. The existing provider still decides which values are usable. A positive ID does not guarantee RPM, temperatures, boost or any other signal.

The service clears cached results and dynamic block ownership on a session change. After a hard loss on the native route, automatic mode gives the standard service another chance. A working route is retained in memory. Restarting the process begins a fresh search. This keeps a setting learned on one vehicle from affecting another. The native session supports one registered tester at a time. Cars that require a second simultaneous body tester can have fewer body readings on that route.

Manual selection is external to the gauges. The experimental service reads a single lower-case mode from `/mnt/hbdebug/cicfw/sport.route` at process start. A file named `SPORT.ROUTE` at the root of USB0 can override it for that process. Invalid content selects standard mode. An absent file leaves the previous choice intact. These files have no effect on stock CFW or the separate test app.

## Build and verify on the host

Check out the pinned CFW revision and set `CFW` to that checkout. Set `SDK` to the isolated-app [kit](build.md). Run from the project root with a native C compiler, Python 3.11+ and Git. Run tests in a fresh output directory. Test ports are local to the host.

```sh
export CFW SDK
work=$(mktemp -d)
python3 tools/build_hybrid.py --cfw "$CFW" --host "$work/service"
python3 tests/hybrid/routes.py "$work/service"
SANITIZE=1 sh tests/hybrid/channel.sh
python3 tests/hybrid/profiles.py --cfw "$CFW" --hybrid "$work/service" --out "$work/profiles"
python3 tests/hybrid/extended.py --cfw "$CFW" --sdk "$SDK" --hybrid "$work/service" --out "$work/cars" --vehicles
python3 tests/hybrid/extended.py --cfw "$CFW" --sdk "$SDK" --hybrid "$work/service" --out "$work/drive" --seconds 300 --check-idle
```

The [builder](../tools/build_hybrid.py) reads six pinned files from Git into a temporary directory before applying the [patch](../hybrid/cfw-0.12.7.patch). The checkout remains intact. The host service accepts `-p` for the mock stock port, `-l` for the client port, `-n` for the mock native port and `-m` for the mode. The optional host-only `-c` points to a test mode file. The channel test exercises the production IPC adapter with mocked QNX calls. Pass an optional path to GNU `sh-elf-run` to execute its low-level checks under SH-4 simulation.

## Target status

The native daemon includes the framework's POSIX socket, thread, file and condition-variable code. It therefore needs the [upstream QNX SH-4 toolchain](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/tools/build.py#L470-L476). The freestanding probe compiler alone cannot build it. With the matching QNX SDP configured, the development build command is `python3 tools/build_hybrid.py --cfw "$CFW" --qnx /path/to/output/cfwdiagd`. The target uses QNX names directly and has no simulated native socket port.

The host tests cannot validate the complete daemon's target ABI, QNX channel ownership, a physical engine reply, or real vehicle startup and shutdown. The target build and those checks remain outstanding. Review the [license notices](../hybrid/NOTICE.md) and validate a stock restoration path before any separate distribution.

## Longer simulations

With `CFW` and `SDK` exported, `SANITIZE=1 sh tests/hybrid/soak.sh` runs two independent checks. The provider processes one virtual hour each of E84 KWP and UDS readings with six interruptions per hour. A second test runs 72,000 scheduled reads over one simulated hour through the patched service worker with mocked QNX calls, six channel failures and a wrapping millisecond counter. These tests use virtual time. They complement the real-time concurrent-client, idle and restart tests above. They do not measure CPU use or frame rate on the head unit.
