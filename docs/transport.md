# Diagnostic transport on stock CFW 0.12.5

Sport Display uses the [shared diagnostic service](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.5/sdk/docs/apps.md#L67-L76). The service [can try another tester](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.5/src/diag/moip.c#L435-L499) if a body controller replies but the engine stays silent. Every tester still needs a working MOST-over-IP connection. [CFW 0.12.5](https://github.com/josemalm32/cic-plugin-framework/releases/tag/v0.12.5) also improves recovery when identification continues to work but subsequent reads fail.

## Can Sport Display select mtp03?

The [stock app API](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.5/include/cicfw/app.h#L89-L122) has no transport selector. The [Sport Data implementation](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/blob/e5e4247ce2204971ac0926ff6c3200cd5adf3dda/src/plat/plat_qnx_sh4.c#L354-L474) uses QNX messaging. A link-only SH-4 module using the three CFW car functions passed the [SDK import check](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.5/sdk/cfw.py#L169-L195). A probe referencing `name_open`, `MsgSend_r`, `TimerTimeout` and `name_close` failed. None of those four symbols appeared in the released app host's dynamic exports.

An E84 X1 N20 owner [reported success with mtp03](https://github.com/josemalm32/cic-plugin-framework/issues/36) after replacing the CFW diagnostic service. This is evidence for that unit and modified service. It cannot establish which transport another CIC supports. A fallback in the upstream `cfwdiagd` would let the service coordinate timeouts and diagnostic clients while keeping Sport Display on the same API.

A [separate executable](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.5/docs/develop/plugins.md#L25-L59) could test whether an affected CIC exposes the channel. It would need a QNX build and a way to launch it. A companion would also need a supported data exchange with Sport Display and coordination with the shared service. The 0.3.0 packages include no companion, alternative transport or service replacement.

## Reading the evidence

1. [Photograph Diagnostics](diagnostics.md) after 60 seconds at idle. Include the CFW version separately if known. Speed and range can come from CIC events while every diagnostic query fails.
2. If the connection opens, check the last probe, engine match and individual channels. A silent engine, an unfamiliar ID and a rejected reading require different follow-up.
3. For `OPEN FAILED 81` with `UNKNOWN`, check again in another session. In two local tests using the stock client and service, both a missing endpoint and an endpoint that accepted the connection and closed early produced this result. It cannot establish whether mtp03 exists. See [CFW issue 23](https://github.com/josemalm32/cic-plugin-framework/issues/23).
4. For code `82`, CFW saw the network report off. Code `83` indicates a setup timeout. Local tests reproduced the timeout when the registry or network status never arrived.

If installed, compare Live Monitor in a separate session. A photo often narrows the failure enough to decide whether [additional logs](diagnostics.md#optional-logs) would help. Local simulations cannot verify a physical CIC.
