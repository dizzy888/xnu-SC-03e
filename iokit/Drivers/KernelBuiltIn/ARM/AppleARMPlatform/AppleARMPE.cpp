//
//  AppleARMPE.cpp
//  AppleARMPlatform
//
//  Created by rms on 5/21/13.
//  Copyright (c) 2013 rms. All rights reserved.
//

#include "AppleARMPE.h"
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
#include "i9100_power_shared.h"
#endif
#include <kern/debug.h>
#include <pexpert/device_tree.h>
#include <pexpert/pexpert.h>

#define HIGH_SCORE  100000
#define super IOPlatformExpert

OSDefineMetaClassAndStructors(AppleARMPE, IODTPlatformExpert);

bool AppleARMPE::init(OSDictionary * propTable)
{
    if (!super::init(propTable)) {
        panic("IOPlatformExpert failed to initialize");
    }
    return true;
}

extern const IORegistryPlane *gIODTPlane;
#if defined(BOARD_CONFIG_QSD8250_LEO) || defined(BOARD_CONFIG_EXYNOS3475_J1XLTE) || defined(BOARD_CONFIG_EXYNOS4210_I9100)
extern void ios7leo_register_sd(IOService *platform);
extern void ios7leo_register_display(IOService *platform);
extern void ios7leo_prepare_root_file();
extern void ios7leo_register_hid_touch(IOService *platform);
extern "C" void ios7leo_prepare_log_reader(void);
#endif
#if defined(BOARD_CONFIG_EXYNOS3475_J1XLTE)
extern void ios7j1_register_sd(IOService *platform);
#endif
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
extern void ios7i9100_register_sd(IOService *platform);
extern void ios7i9100_register_power(IOService *platform);
extern void ios7i9100_register_mali(IOService *platform);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
extern void ios7sc03e_register_audio(IOService *platform);
extern void ios7sc03e_register_wifi(IOService *platform);
extern void ios7sc03e_register_bluetooth(IOService *platform);
#endif
#include "i9100_peripheral_parent_boot.h"
extern "C" int i9100_als_provider_bridge_boot(IOService *platform);
extern "C" int i9100_haptic_provider_bridge_boot(IOService *platform);
extern "C" int i9100_sensor_platform_owner_boot(IOService *platform);
extern "C" int i9100_camera_provider_bridge_boot(IOService *platform);
extern "C" int i9100_audio_provider_bridge_boot(IOService *platform);
extern "C" int i9100_bt_provider_bridge_boot(IOService *platform);
extern "C" int i9100_wifi_provider_bridge_boot(IOService *platform);
extern "C" int i9100_mfc_provider_bridge_boot(IOService *platform);
#endif
#if BOARD_CONFIG_ARMPBA8
extern void ios7lab_register_display(IOService *platform);
extern void ios7lab_register_hid_touch(IOService *platform);
extern void ios7lab_register_sd(IOService *platform);
#endif

void AppleARMPE::registerNVRAMController(IONVRAMController * caller)
{
    publishResource("IONVRAM");
}

bool AppleARMPE::start(IOService * provider)
{
    DTEntry entry;
    char *dtype;
    unsigned int size;

    IOLog("AppleARMPE::start: Welcome to the NeXT generation.\n");

    if (!super::start(provider)) {
        panic("IOPlatformExpert failed to start");
    }

    removeProperty(kIOPlatformMapperPresentKey);
    assert(IOService::getPlatform() == this);
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
    unsigned sharedPower=0;
    (void)PE_parse_boot_argn("i9100sharedpower",&sharedPower,sizeof(sharedPower));
    if(sharedPower)(void)i9100_power_shared_prepare(1);
#endif

    registerService();

    /*
     * Let these time out to let everything else initialize right. 
     */
#if 0
    publishResource("IONVRAM");
    publishResource("IORTC");
#endif

    OSData *        prop;
    bool        ok = false;

    prop = (OSData *) getProvider()->getProperty( gIODTModelKey );
    ok = (0 != prop);

    if( ok )
        populate_model_name((char *) prop->getBytesNoCopy());
    else
        populate_model_name("Power Macintosh");

#if BOARD_CONFIG_ARMPBA8
    ios7lab_register_display(this);
    ios7lab_register_hid_touch(this);
    ios7lab_register_sd(this);
#endif
#if defined(BOARD_CONFIG_QSD8250_LEO) || defined(BOARD_CONFIG_EXYNOS3475_J1XLTE) || defined(BOARD_CONFIG_EXYNOS4210_I9100)
    ios7leo_register_display(this);
    ios7leo_prepare_root_file();
#if defined(BOARD_CONFIG_EXYNOS3475_J1XLTE)
    ios7j1_register_sd(this);
#elif defined(BOARD_CONFIG_EXYNOS4210_I9100)
    /* Kernel-lifetime native parent authority is decided BEFORE the
     * SD registration and any planned native child. i9100parent is
     * default OFF: the call is then a strict no-op with zero
     * alloc/prepare/MMIO and the original SD/power/hid/Mali order is
     * preserved; a failure only leaves the deterministic diagnostic
     * record, never initializes a child and never panics. */
    {
        int bootrc = i9100_peripheral_parent_bootstrap(0);
        if (bootrc) IOLog("i9100: parent bootstrap rc=%d\n", bootrc);
    }
    ios7i9100_register_sd(this);
    ios7i9100_register_power(this);
#else
    ios7leo_prepare_log_reader(); /* optional owned logger before rawmedia publication */
    ios7leo_register_sd(this);
#endif
    ios7leo_register_hid_touch(this);
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
    ios7i9100_register_mali(this);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    ios7sc03e_register_audio(this);
    ios7sc03e_register_wifi(this);
    ios7sc03e_register_bluetooth(this);
#endif
    (void)i9100_als_provider_bridge_boot(this);
    (void)i9100_haptic_provider_bridge_boot(this);
    (void)i9100_sensor_platform_owner_boot(this);
    (void)i9100_camera_provider_bridge_boot(this);
    (void)i9100_audio_provider_bridge_boot(this);
    (void)i9100_bt_provider_bridge_boot(this);
    (void)i9100_wifi_provider_bridge_boot(this);
    (void)i9100_mfc_provider_bridge_boot(this);
#endif
#endif
    return true;
}

const char *AppleARMPE::deleteList(void)
{
    return "";
}

const char *AppleARMPE::excludeList(void)
{
    return ("'chosen', 'memory', 'options', 'aliases'");
}

IOService *AppleARMPE::probe(IOService * provider, SInt32 * score)
{
    return this;
}

bool AppleARMPE::getMachineName(char *name, int maxLength)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    /* iOS 7.1.2 (11D257 / iPhone3,3) MobileGestalt classifies DeviceClass
     * and ProductType from hw.machine. Native Samsung model strings yield
     * NULL DeviceClass, crashing locationd/backupd/datamigrator/mediaserverd. */
    int vmabi = 0;
    if (PE_parse_boot_argn("ios7lab_vmabi", &vmabi, sizeof(vmabi)) && vmabi == 1) {
        if (!name || maxLength < 1) return false;
        strlcpy(name, "iPhone3,3", maxLength);
        return true;
    }
#endif
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
    /* Original iOS6 MobileGestalt classifies DeviceClass from hw.machine
     * using iPhone/iPod/iPad prefixes. The Samsung model falls through to
     * NULL and assetsd calls CFEqual(NULL, CFSTR("iPad")), trapping forever
     * in the inherited undef handler. Supply the selected armv7 userland
     * profile here; device-tree model/compatible stay native. */
    int wireABI = 0;
    PE_parse_boot_argn("i9100hidabi", &wireABI, sizeof(wireABI));
    if (wireABI == 6) {
        if (!name || maxLength < 1) return false;
        strlcpy(name, "iPhone3,1", maxLength);
        return true;
    }
#endif
    OSData *        prop;
    bool        ok = false;

    maxLength--;
    prop = (OSData *) getProvider()->getProperty( gIODTModelKey );
    ok = (0 != prop);

    if( ok )
        strlcpy( name, (const char *) prop->getBytesNoCopy(), maxLength );
    else 
        strlcpy( name, "Power Macintosh", maxLength );
    
    return(true);
}

bool AppleARMPE::getModelName(char *name, int maxLength)
{
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    /* iOS 7.1.2 (11D257) mediaserverd, SpringBoard, and CommCenter resolve
     * board plists (e.g. MediaToolbox/N92/RegionalVolumeLimits.plist,
     * N92AP.plist) from hw.model (HWModelStr). Keep DT compatible native. */
    int vmabi = 0;
    if (PE_parse_boot_argn("ios7lab_vmabi", &vmabi, sizeof(vmabi)) && vmabi == 1) {
        if (!name || maxLength < 1) return false;
        strlcpy(name, "N92AP", maxLength);
        return true;
    }
#endif
#if defined(BOARD_CONFIG_EXYNOS4210_I9100)
    /* iOS6 CommCenterClassic asks MobileGestalt for HWModelStr, then parses
     * an uppercase board letter, number and AP suffix. The native Samsung
     * compatible string fails that parser and its "success" assertion.
     * Match the selected iPhone3,1 userland profile without changing DT
     * model/compatible or advertising a working modem. */
    int wireABI = 0;
    PE_parse_boot_argn("i9100hidabi", &wireABI, sizeof(wireABI));
    if (wireABI == 6) {
        if (!name || maxLength < 1) return false;
        strlcpy(name, "N90AP", maxLength);
        return true;
    }
#endif
    return super::getModelName(name, maxLength);
}
