import asyncio

from bleak import BleakClient, BleakScanner


async def main():
    print("scanning...")
    devices = await BleakScanner.discover(timeout=8.0, return_adv=True)

    found = None
    for addr, pair in devices.items():
        dev, adv = pair
        name = dev.name or adv.local_name or ""
        if "Cardputer" in name:
            found = (addr, name, adv)
            print(f"adv: name={name} rssi={adv.rssi} uuids={adv.service_uuids}")

    if not found:
        print("NOT FOUND")
        return

    addr = found[0]
    print(f"connecting {addr} ...")
    async with BleakClient(addr, timeout=20) as client:
        print("connected:", client.is_connected)
        for svc in client.services:
            print(f"SERVICE {svc.uuid} {svc.description}")
            for ch in svc.characteristics:
                print(f"   CHAR {ch.uuid} handle={ch.handle} props={ch.properties}")
        try:
            rmap = await client.read_gatt_char("00002a4b-0000-1000-8000-00805f9b34fb")
            print(f"report map length = {len(rmap)} bytes")
        except Exception as e:
            print("read report map failed:", e)


asyncio.run(main())
