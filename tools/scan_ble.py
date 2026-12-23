import asyncio
from bleak import BleakScanner


async def main():
    found = []

    def cb(dev, adv):
        name = dev.name or adv.local_name
        if name and "Cardputer" in name:
            uuids = [str(u) for u in (adv.service_uuids or [])]
            if name not in [f[0] for f in found]:
                found.append((name, f"{adv.rssi}dBm", uuids))
                print(f"FOUND name={name} addr={dev.address} rssi={adv.rssi} uuid={uuids}")

    async with BleakScanner(detection_callback=cb) as scanner:
        await asyncio.sleep(7.0)

    if not found:
        print("NOT FOUND")
    else:
        print("OK")


asyncio.run(main())
