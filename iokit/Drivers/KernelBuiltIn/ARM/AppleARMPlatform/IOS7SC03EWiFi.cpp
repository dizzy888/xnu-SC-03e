/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Built-in IO80211Controller + IO80211Interface IOKit registry provider for
 * iOS 7.1.2 wifid on Samsung Galaxy S III alpha (SC-03E, BCM4334).
 */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)

#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSBoolean.h>
#include "sc03e_wifi.h"

class IONetworkController : public IOService {
    OSDeclareDefaultStructors(IONetworkController)
};
class IOEthernetController : public IONetworkController {
    OSDeclareDefaultStructors(IOEthernetController)
};
class IO80211Controller : public IOEthernetController {
    OSDeclareDefaultStructors(IO80211Controller)
};

class IONetworkInterface : public IOService {
    OSDeclareDefaultStructors(IONetworkInterface)
};
class IOEthernetInterface : public IONetworkInterface {
    OSDeclareDefaultStructors(IOEthernetInterface)
};
class IO80211Interface : public IOEthernetInterface {
    OSDeclareDefaultStructors(IO80211Interface)
};

OSDefineMetaClassAndStructors(IONetworkController, IOService)
OSDefineMetaClassAndStructors(IOEthernetController, IONetworkController)
OSDefineMetaClassAndStructors(IO80211Controller, IOEthernetController)
OSDefineMetaClassAndStructors(IONetworkInterface, IOService)
OSDefineMetaClassAndStructors(IOEthernetInterface, IONetworkInterface)
OSDefineMetaClassAndStructors(IO80211Interface, IOEthernetInterface)

static IOService *gWifiPlatform;
static IO80211Controller *gWifiCtl;
static IO80211Interface *gWifiIf;

extern "C" void ios7sc03e_wifi_publish_iokit(const uint8_t mac[6])
{
    if (gWifiIf || !gWifiPlatform) return;

    IO80211Controller *ctl = new IO80211Controller;
    if (!ctl) return;
    if (!ctl->init() || !ctl->attach(gWifiPlatform)) {
        ctl->release();
        return;
    }
    ctl->setName("IO80211Controller");
    ctl->setProperty("IOModel", "BCM4334");
    ctl->setProperty("IOVendor", "Broadcom");
    ctl->registerService();
    gWifiCtl = ctl;

    IO80211Interface *ifc = new IO80211Interface;
    if (!ifc) return;
    if (!ifc->init() || !ifc->attach(ctl)) {
        ifc->release();
        return;
    }
    ifc->setName("en0");
    ifc->setProperty("BSD Name", "en0");
    ifc->setProperty("IOInterfaceNamePrefix", "en");
    ifc->setProperty("IOInterfaceUnit", (unsigned long long)0U, 32);
    ifc->setProperty("IOInterfaceType", 6U, 32);
    ifc->setProperty("IOMediaAddressLength", 6U, 32);
    ifc->setProperty("IOMaxTransferUnit", 1500U, 32);
    if (mac) {
        OSData *md = OSData::withBytes(mac, 6);
        if (md) { ifc->setProperty("IOMACAddress", md); md->release(); }
    }
    ifc->setProperty("IOPrimaryInterface", kOSBooleanTrue);
    ifc->setProperty("IOBuiltin", kOSBooleanTrue);
    ifc->setProperty("IO80211InterfaceWiFiPrimary", kOSBooleanTrue);
    ifc->registerService();
    gWifiIf = ifc;
    IOLog("SC03E WIFI published IO80211Controller + IO80211Interface (en0)\n");
}

void ios7sc03e_register_wifi(IOService *platform)
{
    if (!platform) return;
    gWifiPlatform = platform;
    sc03e_wifi_start_async();
}

#endif /* BOARD_CONFIG_EXYNOS4412_SC03E */
