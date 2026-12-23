"""强制解除配对后重新配对，让 Windows 重新发现 GATT 服务"""
import asyncio
import sys

from bleak import BleakClient, BleakScanner

ADDR = "AA:BB:CC:DD:EE:FF"   # 改成你的 Cardputer 的 BLE 地址
NAME = "Cardputer Presenter"


async def main():
    dev = await BleakScanner.find_device_by_address(ADDR, timeout=15.0)
    if dev is None:
        print("device not found")
        return 1
    print("found", dev.name, dev.address)

    client = BleakClient(dev)
    try:
        await client.unpair()
        print("UNPAIR OK")
    except Exception as e:
        print("unpair failed:", type(e).__name__, e)
    await asyncio.sleep(2)

    dev = await BleakScanner.find_device_by_address(ADDR, timeout=15.0)
    client = BleakClient(dev)
    await client.connect()
    print("connected:", client.is_connected)
    try:
        paired = await client.pair()
        print("PAIR", "OK" if paired else "FAIL")
    except Exception as e:
        print("pair failed:", type(e).__name__, e)
    await asyncio.sleep(2)
    for s in client.services:
        print("   ", s.uuid, s.description)
    await client.disconnect()
    return 0


sys.exit(asyncio.run(main()))
