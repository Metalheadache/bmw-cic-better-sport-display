# Diagnostic transport on stock CFW 0.12.4

Sport Display uses the [shared diagnostic service](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/sdk/docs/apps.md#L67-L75). The [0.12.4 route selection](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/src/diag/moip.c#L419-L497) can try another tester when a body controller replies but the engine stays silent. Every tester still needs the same MOST-over-IP connection. A failure opening that connection needs separate investigation. See [CFW issue 23](https://github.com/josemalm32/cic-plugin-framework/issues/23).

## Can an isolated app select mtp03?

There is no transport selector in the stock app API. The [Sport Data implementation](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/blob/e5e4247ce2204971ac0926ff6c3200cd5adf3dda/src/plat/plat_qnx_sh4.c#L354-L379) uses QNX messaging. A link-only SH-4 test module referencing `name_open`, `MsgSend_r`, `TimerTimeout` and `name_close` failed the official SDK import check. None of those four symbols appeared in the stock 0.12.4 app host's dynamic exports. Sport Display uses no direct QNX calls.

The preferred solution is an alternate transport in upstream `cfwdiagd`. The service could own timeouts and coordinate access across apps while the existing Sport Display code continues to use the same API. This requires upstream support.

A [separate executable](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/docs/develop/plugins.md#L25-L59) could test whether an affected CIC exposes the channel. It would need a QNX build, manual launch and a real unit. A permanent companion would also need a supported way to exchange readings with the isolated app and coordinate with the shared diagnostic service. No companion or alternative transport ships in this build.

## Evidence needed

1. Record the installed app and CFW versions and [collect the logs](diagnostics.md). Check Live Monitor separately. Region and chassis alone cannot determine which transport works.
2. If an engine responds, check identification and per-reading results. An unmatched ID, a rejected read or an engine timeout with a working body route each needs its own diagnosis.
3. If repeated attempts after startup fail before any route opens (`reason=81 network=unknown`), confirm the same failure in a second session. Older versions omit the network hint. An explicit `network=off` calls for checking network availability first.
4. Only after confirming a connection failure, consider a separate opt-in test on the affected unit. With other diagnostic clients stopped, use one time-limited, read-only identification request and close the channel. Verify the responding ECU before evaluating live readings.

The host tests simulate MOST-over-IP replies and a missing service. They cannot establish whether a particular CIC supports `mtp03`.
