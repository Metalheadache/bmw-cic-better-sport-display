"""Render the compatibility page from compiled matches and the matching upstream inventory."""
from collections import defaultdict
import json
import re


def render(read, compiled, version, pin):
    inventory = {row["ecu"]: row for row in json.loads(read("profiles/ef/coverage.json"))}
    matches = re.findall(r'\{0x(1[23]),([01]),0x([0-9a-f]+),"([^"]+)","([^"]+)",[01],"([^"]*)",ef_', compiled)
    groups = defaultdict(list)
    nums = defaultdict(dict)
    series = defaultdict(set)
    for address, kwp, index, variant, name, family in matches:
        proto = "KWP" if int(kwp) else "UDS"
        ids = [i for i in inventory[name]["identifiers"] if i["address"] == address and
               int(i["diag"], 16) == int(index, 16) and i["protocol"] == proto and
               (variant == "*" or i["variant"] == variant)]
        if not ids:
            raise ValueError("No inventory row for " + name)
        # "MS S65" is part of the V10 controller name. Its engine is the S85.
        if name in {"MS_S65", "MS_S65_2", "MS_S65_3"}:
            if variant != "4A59" or not all("10 Zylinder S85" in i["name"] for i in ids):
                raise ValueError("Review the S85 label for " + name)
            family = "S85"
        code = index.upper().zfill(4 if int(kwp) else 6)
        if variant != "*":
            code = variant + "/" + code
        groups[address, name, family, proto].append(code)
        series[name, family].update(i["series"] for i in ids)
    if len(matches) != 182 or len({key[1] for key in groups}) != 85:
        raise ValueError("Review changed mapping counts before updating documentation")

    lines = [
        "# Engine profiles · 发动机配置",
        "",
        "Match the ECU and diagnostic identifier. Chassis codes alone can't determine fitment 100%, search for engine family and ECU to make sure.",
        "",
        "请按发动机电脑型号和诊断标识匹配。仅凭底盘代号无法完全确认是否适配，请查找对应的发动机系列和 ECU 进行核对。",
        "",
        "✓ = decoder available · 有解码规则　　— = unavailable · 无对应读数　　＊ = additional MSS60 identity check · 需额外核对 MSS60 识别信息",
        "",
        "The app tries the primary address first. It only checks the secondary address if no usable primary match is found. It never combines two banks.",
        "",
        "应用优先匹配主控，仅在未找到可用主控配置时尝试副控，不合并两侧数据。",
        "",
        "The S65 V8 uses MSS60. The similarly named MS_S65 controllers belong to the S85 V10.",
        "",
        "S65 V8 使用 MSS60。名称相似的 MS_S65 系列控制器用于 S85 V10。",
    ]
    active = set()
    for address, title in [("12", "Primary · 主控"), ("13", "Secondary · 副控")]:
        lines += ["", f"## {title} · 0x{address}", "",
                  "| ECU | Family 引擎 | Examples 底盘示例 | RPM 转速 | Coolant 水温 | Oil 油温 | ECU voltage 供电电压 | Protocol · IDs 诊断标识 |",
                  "|---|---|---|:---:|:---:|:---:|:---:|---|"]
        for (addr, name, family, proto), codes in sorted(groups.items()):
            if addr != address:
                continue
            profile = read("profiles/ef/" + name + ".profile")
            signals = {int(i) for i in re.findall(r"^value (\d+) ", profile, re.M)}
            if signals & {0, 1, 2}:
                active.update(series[name, family])
            nums[addr][name] = signals
            marks = ["✓" if i in signals else "—" for i in (0, 1, 2, 36)]
            if name == "MSS60":
                marks[1] = "＊"
            lines.append("| " + " | ".join([name, family or "—", ", ".join(sorted(series[name, family])),
                                              *marks, proto + " " + ", ".join(codes)]) + " |")
    lines += ["", "EDME82 only maps pedal position. Sport Display skips it. / EDME82 仅提供踏板位置，本应用会跳过该配置。", "",
              f"Source · 数据来源　[Live Monitor v{version}](https://github.com/josemalm32/cic-live-monitor/tree/{pin}/profiles/ef) · [compiled matches](../app/live/profiles/ef.inc)", ""]
    for addr, values in nums.items():
        print(addr, len(values), [sum(i in signals for signals in values.values()) for i in (0, 1, 2, 36)])
    print("Inventory examples with display data:", ", ".join(sorted(active)))
    return "\n".join(lines)
