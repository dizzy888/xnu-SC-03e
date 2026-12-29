/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Built-in IOSerialBSDClient IORegistry publisher for SC-03E Bluetooth UART0
 * (/dev/uart.bluetooth & /dev/cu.bluetooth) matched by iOS 7.1.2 BTServer.
 */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)

#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IORegistryEntry.h>
#include <libkern/c++/OSData.h>
#include "sc03e_bt.h"

extern const IORegistryPlane *gIODTPlane;

class IOSerialBSDClient : public IOService {
    OSDeclareDefaultStructors(IOSerialBSDClient)
};
class IOS7SC03EBluetoothDT : public IOService {
    OSDeclareDefaultStructors(IOS7SC03EBluetoothDT)
};

OSDefineMetaClassAndStructors(IOSerialBSDClient, IOService)
OSDefineMetaClassAndStructors(IOS7SC03EBluetoothDT, IOService)

static IOService *gBtPlatform;
static IOSerialBSDClient *gBtSerial;
static IOS7SC03EBluetoothDT *gBtDtNode;

extern "C" void ios7sc03e_bt_publish_iokit(void)
{
    if (!gBtDtNode && gIODTPlane && gBtPlatform) {
        IORegistryEntry *parent = IORegistryEntry::fromPath("/arm-io", gIODTPlane);
        if (!parent) parent = IORegistryEntry::fromPath("/", gIODTPlane);
        if (parent) {
            IOS7SC03EBluetoothDT *dt = new IOS7SC03EBluetoothDT;
            if (dt && dt->init() && dt->attach(gBtPlatform)) {
                dt->setName("bluetooth");
                uint8_t mac[6] = { 0x88, 0x30, 0x8A, 0xE8, 0xB5, 0x61 };
                if (sc03e_bt_st.bdaddr[0] | sc03e_bt_st.bdaddr[1] | sc03e_bt_st.bdaddr[2]) {
                    for (int i = 0; i < 6; i++) mac[i] = sc03e_bt_st.bdaddr[i];
                }
                OSData *macData = OSData::withBytes(mac, 6);
                if (macData) {
                    dt->setProperty("local-mac-address", macData);
                    IORegistryEntry *chosen = IORegistryEntry::fromPath("/chosen", gIODTPlane);
                    if (chosen) {
                        chosen->setProperty("mac-address-bluetooth0", macData);
                        chosen->release();
                    }
                    macData->release();
                }
                dt->setProperty("compatible", "bluetooth,bcm4334");
                dt->setProperty("device_type", "bluetooth");
                dt->setProperty("chip-id", (unsigned long long)0x4334U, 32);
                uint32_t bt_speed = 115200U;
                uint32_t bt_enc   = 1U; /* H4 UART transport */
                OSData *spdData = OSData::withBytes(&bt_speed, sizeof(bt_speed));
                if (spdData) {
                    dt->setProperty("transport-speed", spdData);
                    spdData->release();
                }
                OSData *encData = OSData::withBytes(&bt_enc, sizeof(bt_enc));
                if (encData) {
                    dt->setProperty("transport-encoding", encData);
                    encData->release();
                }
                dt->attachToParent(parent, gIODTPlane);
                dt->registerService();
                gBtDtNode = dt;
                IOLog("SC03E BT published IOService+IODT bluetooth node (mac=%02x:%02x:%02x:%02x:%02x:%02x)\n",
                    mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            } else if (dt) {
                dt->release();
            }
            parent->release();
        }
    }
    if (gBtSerial || !gBtPlatform) return;
    IOSerialBSDClient *s = new IOSerialBSDClient;
    if (!s) return;
    if (!s->init() || !s->attach(gBtPlatform)) {
        s->release();
        return;
    }
    s->setName("com.apple.uart.bluetooth");
    s->setProperty("IOTTYBaseName", "uart.bluetooth");
    s->setProperty("IOTTYDevice", "uart.bluetooth");
    s->setProperty("IOCalloutDevice", "/dev/cu.bluetooth");
    s->setProperty("IODialinDevice", "/dev/uart.bluetooth");
    s->setProperty("IOSerialBSDClientType", "IOSerialStream");
    s->registerService();
    gBtSerial = s;
    IOLog("SC03E BT published IOSerialBSDClient (/dev/cu.bluetooth, /dev/uart.bluetooth)\n");
}

void ios7sc03e_register_bluetooth(IOService *platform)
{
    if (!platform) return;
    gBtPlatform = platform;
    sc03e_bt_start_async();
}

#endif /* BOARD_CONFIG_EXYNOS4412_SC03E */
