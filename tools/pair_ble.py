import asyncio

from bleak import BleakClient, BleakScanner


async def find():
    devices = await BleakScanner.discover(timeout=8.0, return_adv=True)
    for addr, (dev, adv) in devices.items():
        name = dev.name or adv.local_name or ""
        if "Cardputer" in name:
            return addr, name
    return None, None


async def main():
    addr, name = await find()
    if not addr:
        print("NOT FOUND")
        return
    print(f"found {name} {addr}")

    client = BleakClient(addr, timeout=25)
    await client.connect()
    print("connected:", client.is_connected)
    try:
        await client.pair()
        print("PAIR OK")
    except Exception as e:
        print("PAIR FAILED:", type(e).__name__, e)

    await asyncio.sleep(3)
    try:
        print("services after pair:")
        for s in client.services:
            print("  ", s.uuid, s.description)
    except Exception as e:
        print("enumerate failed:", e)

    try:
        await client.disconnect()
    except Exception:
        pass


asyncio.run(main())
