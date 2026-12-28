/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Built-in IOAudio2Device + IOAudio2DeviceUserClient driver for iOS 7.1.2
 * mediaserverd (HAL_IOA2PhysicalDevice) on Samsung Galaxy S III alpha (SC-03E).
 *
 * Streams 48 kHz 16-bit stereo PCM from CoreAudio's shared ring buffer to
 * Exynos 4412 I2S0 + Wolfson WM1811 Class-D speaker / headphone outputs.
 */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)

#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <libkern/c++/OSBoolean.h>
#include "sc03e_audio.h"

extern "C" {
#include <mach/mach_time.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <mach/thread_policy.h>
extern kern_return_t kernel_thread_start(thread_continue_t continuation,
    void *parameter, thread_t *new_thread);
extern kern_return_t thread_policy_set(thread_t thread,
    thread_policy_flavor_t flavor, thread_policy_t policy_info,
    mach_msg_type_number_t count);
}

#define SC03E_AUDIO_SR          48000U
#define SC03E_AUDIO_RING_FRAMES 16384U /* 341.33 ms ring buffer (64 KiB) */
#define SC03E_AUDIO_RING_BYTES  (SC03E_AUDIO_RING_FRAMES * 4U)

/* Matches HAL_IOA2PhysicalDevice::_GetZeroTimeStamp lockless read layout */
struct sc03e_ioa2_status {
    volatile uint64_t sample_time;
    volatile uint64_t host_time;
    volatile uint64_t seed;
    volatile uint64_t reserved[2];
};

class IOAudio2Device;

class IOAudio2DeviceUserClient : public IOUserClient {
    OSDeclareDefaultStructors(IOAudio2DeviceUserClient)
    IOAudio2Device *fDevice;
    mach_port_t fNotifyPort;
public:
    virtual bool initWithTask(task_t owningTask, void *securityID,
        UInt32 type, OSDictionary *properties);
    virtual bool start(IOService *provider);
    virtual void free(void);
    virtual IOReturn clientClose(void);
    virtual IOReturn clientDied(void);
    virtual IOReturn registerNotificationPort(mach_port_t port, UInt32 type, io_user_reference_t refCon);
    virtual IOReturn registerNotificationPort(mach_port_t port, UInt32 type, UInt32 refCon);
    virtual IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory);
    virtual IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
        IOExternalMethodDispatch *dispatch, OSObject *target, void *reference);
};

class IOAudio2Device : public IOService {
    OSDeclareDefaultStructors(IOAudio2Device)
    IOLock *fLock;
    IOBufferMemoryDescriptor *fStatusMD;
    IOBufferMemoryDescriptor *fOutMD;
    IOBufferMemoryDescriptor *fInMD;
    struct sc03e_ioa2_status *fStatus;
    uint32_t *fOutRing;
    volatile int fRunning;
    int fThreadStarted;
    uint8_t fVolume;
    uint8_t fMuted;
    volatile uint64_t fSeed;
    volatile uint64_t fStartHost;
    uint64_t fTicksPerSec;
    uint64_t fStepTicks;

    static void pumpEntry(void *param, wait_result_t waitResult);
    void pumpLoop(void);
    void publishAudioProperties(void);
public:
    virtual bool init(OSDictionary *dict = 0);
    virtual bool start(IOService *provider);
    virtual void free(void);
    virtual IOReturn newUserClient(task_t owningTask, void *securityID,
        UInt32 type, OSDictionary *properties, IOUserClient **handler);

    IOReturn startIO(void);
    IOReturn stopIO(void);
    IOReturn setControlValue(uint32_t cid, uint32_t val, uint32_t *outVal);
    IOReturn mapMemory(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory);
};

OSDefineMetaClassAndStructors(IOAudio2Device, IOService)
OSDefineMetaClassAndStructors(IOAudio2DeviceUserClient, IOUserClient)

static void dictSetU32(OSDictionary *d, const char *k, uint32_t v)
{
    OSNumber *n = OSNumber::withNumber((unsigned long long)v, 32);
    if (n) { d->setObject(k, n); n->release(); }
}

static void dictSetU64(OSDictionary *d, const char *k, uint64_t v)
{
    OSNumber *n = OSNumber::withNumber((unsigned long long)v, 64);
    if (n) { d->setObject(k, n); n->release(); }
}

static OSDictionary *makePcmFormatDict(uint32_t sr, bool withRange)
{
    OSDictionary *f = OSDictionary::withCapacity(12);
    if (!f) return 0;
    dictSetU64(f, "sample rate", (uint64_t)sr << 32);
    dictSetU32(f, "format ID", 0x6C70636DU);    /* 'lpcm' */
    dictSetU32(f, "format flags", 0x0000000CU); /* SignedInteger | Packed */
    dictSetU32(f, "bytes per packet", 4U);
    dictSetU32(f, "frames per packet", 1U);
    dictSetU32(f, "bytes per frame", 4U);
    dictSetU32(f, "channels per frame", 2U);
    dictSetU32(f, "bits per channel", 16U);
    if (withRange) {
        dictSetU64(f, "min sample rate", (uint64_t)sr << 32);
        dictSetU64(f, "max sample rate", (uint64_t)sr << 32);
    }
    return f;
}

static void addVolCtrl(OSArray *ctrls, uint32_t cid, uint32_t scope, uint32_t elem, uint32_t val)
{
    OSDictionary *c = OSDictionary::withCapacity(12);
    OSArray *rmap = OSArray::withCapacity(1);
    OSDictionary *rent = OSDictionary::withCapacity(4);
    if (c && rmap && rent) {
        dictSetU32(c, "control ID", cid);
        dictSetU32(c, "base class", 0x6C65766CU); /* 'levl' */
        dictSetU32(c, "class",      0x766C6D65U); /* 'vlme' */
        dictSetU32(c, "scope",      scope);
        dictSetU32(c, "element",    elem);
        dictSetU32(c, "value",      val);
        dictSetU32(c, "minimum value", 0U);
        dictSetU32(c, "maximum value", 100U);
        dictSetU32(rent, "start int value", 0U);
        dictSetU64(rent, "start db value",  ((uint64_t)(int64_t)-57) << 32);
        dictSetU32(rent, "integer steps",   100U);
        dictSetU64(rent, "db per step",     (57ULL << 32) / 100ULL);
        rmap->setObject(rent);
        c->setObject("range map", rmap);
        ctrls->setObject(c);
    }
    if (rent) rent->release();
    if (rmap) rmap->release();
    if (c) c->release();
}

static void addBoolCtrl(OSArray *ctrls, uint32_t cid, uint32_t cls, uint32_t scope, uint32_t elem, uint32_t val)
{
    OSDictionary *c = OSDictionary::withCapacity(8);
    if (c) {
        dictSetU32(c, "control ID", cid);
        dictSetU32(c, "base class", 0x746F676CU); /* 'togl' */
        dictSetU32(c, "class",      cls);
        dictSetU32(c, "scope",      scope);
        dictSetU32(c, "element",    elem);
        dictSetU32(c, "value",      val);
        ctrls->setObject(c);
        c->release();
    }
}

static void addSelItem(OSArray *sels, uint32_t val, const char *name)
{
    OSDictionary *it = OSDictionary::withCapacity(4);
    OSString *ns = OSString::withCString(name);
    if (it && ns) {
        dictSetU32(it, "value", val);
        it->setObject("name", ns);
        dictSetU32(it, "kind", 0U);
        sels->setObject(it);
    }
    if (ns) ns->release();
    if (it) it->release();
}

static void addSelCtrl(OSArray *ctrls, uint32_t cid, uint32_t cls, uint32_t scope, uint32_t elem, uint32_t val, OSArray *sels)
{
    OSDictionary *c = OSDictionary::withCapacity(8);
    if (c && sels) {
        dictSetU32(c, "control ID", cid);
        dictSetU32(c, "base class", 0x736C6374U); /* 'slct' */
        dictSetU32(c, "class",      cls);
        dictSetU32(c, "scope",      scope);
        dictSetU32(c, "element",    elem);
        dictSetU32(c, "value",      val);
        c->setObject("selectors", sels);
        ctrls->setObject(c);
    }
    if (c) c->release();
}

void IOAudio2Device::publishAudioProperties(void)
{
    setName("IOAudio2Device");
    setProperty("device UID", "Codec");
    setProperty("device name", "Built-In Speaker");
    setProperty("device manufacturer", "Samsung");
    setProperty("transport type", 0x626C746EU, 32); /* 'bltn' */
    setProperty("clock domain", 1U, 32);
    setProperty("sample rate", (unsigned long long)SC03E_AUDIO_SR << 32, 64);
    setProperty("io buffer frame size", SC03E_AUDIO_RING_FRAMES, 32);
    setProperty("output latency", 256U, 32);
    setProperty("output safety offset", 256U, 32);
    setProperty("input latency", 256U, 32);
    setProperty("input safety offset", 256U, 32);
    setProperty("MaxOutputChannelCount", 2U, 32);
    setProperty("MaxInputChannelCount", 2U, 32);
    setProperty("is running", (unsigned long long)0U, 32);

    /* Output stream 1 ('spkr') & Input stream 2 ('imic') */
    const char *keys[2] = { "output streams", "input streams" };
    uint32_t sids[2] = { 1U, 2U };
    uint32_t terms[2] = { 0x73706B72U /* 'spkr' */, 0x696D6963U /* 'imic' */ };
    for (int s = 0; s < 2; s++) {
        OSArray *arr = OSArray::withCapacity(1);
        OSDictionary *st = OSDictionary::withCapacity(8);
        OSDictionary *cf = makePcmFormatDict(SC03E_AUDIO_SR, false);
        OSArray *afArr = OSArray::withCapacity(1);
        OSDictionary *af = makePcmFormatDict(SC03E_AUDIO_SR, true);
        if (arr && st && cf && afArr && af) {
            dictSetU32(st, "stream ID", sids[s]);
            dictSetU32(st, "starting channel", 1U);
            dictSetU32(st, "terminal type", terms[s]);
            st->setObject("current format", cf);
            afArr->setObject(af);
            st->setObject("available formats", afArr);
            arr->setObject(st);
            setProperty(keys[s], arr);
        }
        if (af) af->release();
        if (afArr) afArr->release();
        if (cf) cf->release();
        if (st) st->release();
        if (arr) arr->release();
    }

    /* Controls matching AppleEmbeddedAudioDevice layout */
    OSArray *ctrls = OSArray::withCapacity(24);
    if (ctrls) {
        const uint32_t OUTP = 0x6F757470U, INPT = 0x696E7074U, GLOB = 0x676C6F62U;
        const uint32_t MUTE = 0x6D757465U, DMUT = 0x646D7574U, JACK = 0x6A61636BU;
        const uint32_t DSRC = 0x64737263U, CLCK = 0x636C636BU;
        addVolCtrl(ctrls, 305U, OUTP, 0U, fVolume);
        addBoolCtrl(ctrls, 303U, MUTE, OUTP, 0U, 0U);
        addBoolCtrl(ctrls, 304U, DMUT, OUTP, 0U, 0U);
        addVolCtrl(ctrls, 306U, OUTP, 1U, fVolume);
        addBoolCtrl(ctrls, 307U, MUTE, OUTP, 1U, 0U);
        addVolCtrl(ctrls, 308U, OUTP, 2U, fVolume);
        addBoolCtrl(ctrls, 309U, MUTE, OUTP, 2U, 0U);
        addVolCtrl(ctrls, 311U, OUTP, 3U, fVolume);
        addBoolCtrl(ctrls, 312U, MUTE, OUTP, 3U, 0U);
        addVolCtrl(ctrls, 313U, OUTP, 4U, fVolume);
        addBoolCtrl(ctrls, 314U, MUTE, OUTP, 4U, 0U);

        OSArray *osels = OSArray::withCapacity(2);
        if (osels) {
            addSelItem(osels, 0x73706B72U, "Speaker");
            addSelItem(osels, 0x72637672U, "Receiver");
            addSelCtrl(ctrls, 316U, DSRC, OUTP, 0U, 0x73706B72U, osels);
            osels->release();
        }
        OSArray *ssels = OSArray::withCapacity(1);
        if (ssels) {
            addSelItem(ssels, 0x73706B72U, "Speaker");
            addSelCtrl(ctrls, 310U, DSRC, OUTP, 2U, 0x73706B72U, ssels);
            ssels->release();
        }

        addVolCtrl(ctrls, 368U, INPT, 0U, 80U);
        addBoolCtrl(ctrls, 367U, MUTE, INPT, 0U, 0U);
        addBoolCtrl(ctrls, 301U, JACK, INPT, 0U, 0U);
        OSArray *isels = OSArray::withCapacity(1);
        if (isels) {
            addSelItem(isels, 0x696D6963U, "Internal microphone");
            addSelCtrl(ctrls, 369U, DSRC, INPT, 0U, 0x696D6963U, isels);
            isels->release();
        }

        OSArray *csels = OSArray::withCapacity(2);
        if (csels) {
            addSelItem(csels, 0x6932734DU, "I2S Master");
            addSelItem(csels, 0x69327353U, "I2S Slave");
            addSelCtrl(ctrls, 302U, CLCK, GLOB, 0U, 0x6932734DU, csels);
            csels->release();
        }
        setProperty("controls", ctrls);
        ctrls->release();
    }
}

bool IOAudio2Device::init(OSDictionary *dict)
{
    if (!IOService::init(dict)) return false;
    fLock = 0; fStatusMD = 0; fOutMD = 0; fInMD = 0;
    fStatus = 0; fOutRing = 0;
    fRunning = 0; fThreadStarted = 0;
    fVolume = 80U; fMuted = 0U;
    fSeed = 1ULL; fStartHost = 0ULL;
    fTicksPerSec = 24000000ULL; fStepTicks = 18000ULL;
    return true;
}

bool IOAudio2Device::start(IOService *provider)
{
    if (!IOService::start(provider)) return false;
    fLock = IOLockAlloc();
    if (!fLock) return false;

    AbsoluteTime oneSec, step;
    nanoseconds_to_absolutetime(1000000000ULL, &oneSec);
    nanoseconds_to_absolutetime(750000ULL, &step);
    fTicksPerSec = __OSAbsoluteTime(oneSec);
    if (!fTicksPerSec) fTicksPerSec = 24000000ULL;
    fStepTicks = __OSAbsoluteTime(step);
    if (!fStepTicks) fStepTicks = fTicksPerSec / 1333ULL;

    fStatusMD = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
        kIOMemoryKernelUserShared | kIODirectionInOut, 4096U, 4096U);
    fOutMD = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
        kIOMemoryKernelUserShared | kIODirectionInOut, SC03E_AUDIO_RING_BYTES, 4096U);
    fInMD = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
        kIOMemoryKernelUserShared | kIODirectionInOut, SC03E_AUDIO_RING_BYTES, 4096U);
    if (!fStatusMD || !fOutMD || !fInMD) return false;

    fStatus = (struct sc03e_ioa2_status *)fStatusMD->getBytesNoCopy();
    fOutRing = (uint32_t *)fOutMD->getBytesNoCopy();
    void *inRing = fInMD->getBytesNoCopy();
    if (!fStatus || !fOutRing || !inRing) return false;

    bzero(fStatus, 4096U);
    bzero(fOutRing, SC03E_AUDIO_RING_BYTES);
    bzero(inRing, SC03E_AUDIO_RING_BYTES);
    fStatus->sample_time = 0ULL;
    fStatus->host_time = mach_absolute_time();
    fStatus->seed = 1ULL;

    int hwrc = sc03e_audio_hw_init();
    IOLog("SC03E AUDIO IOAudio2Device hw=%d wm1811=%u id=0x%04x i2c=%u i2s0=%u\n",
        hwrc, (unsigned)sc03e_audio_diag_info.wm1811_ok,
        (unsigned)sc03e_audio_diag_info.wm1811_id,
        (unsigned)sc03e_audio_diag_info.i2c_mode,
        (unsigned)sc03e_audio_diag_info.i2s0_ok);

    publishAudioProperties();
    registerService();
    return true;
}

void IOAudio2Device::free(void)
{
    if (fStatusMD) { fStatusMD->release(); fStatusMD = 0; }
    if (fOutMD) { fOutMD->release(); fOutMD = 0; }
    if (fInMD) { fInMD->release(); fInMD = 0; }
    if (fLock) { IOLockFree(fLock); fLock = 0; }
    IOService::free();
}

void IOAudio2Device::pumpEntry(void *param, wait_result_t waitResult)
{
    (void)waitResult;
    IOAudio2Device *self = (IOAudio2Device *)param;
    if (self) self->pumpLoop();
}

void IOAudio2Device::pumpLoop(void)
{
    uint32_t rd_idx = 0U;
    uint64_t total_frames = 0ULL;
    uint64_t start_host = 0ULL;
    uint64_t last_seed = 0ULL;
    int was_running = 0;

    for (;;) {
        IOLockLock(fLock);
        if (!fRunning || !fOutRing) {
            if (was_running) {
                sc03e_i2s0_set_active(0);
                was_running = 0;
            }
            IOLockSleep(fLock, (void *)&fRunning, THREAD_UNINT);
            IOLockUnlock(fLock);
            continue;
        }
        uint64_t cur_seed = fSeed;
        if (!was_running || cur_seed != last_seed) {
            rd_idx = 0U;
            total_frames = 0ULL;
            start_host = fStartHost ? fStartHost : mach_absolute_time();
            last_seed = cur_seed;
            sc03e_i2s0_set_active(1);
            was_running = 1;
        }

        __asm__ volatile("dmb sy" ::: "memory");
        uint64_t now = mach_absolute_time();
        uint64_t target_frames = (now >= start_host)
            ? (((now - start_host) * (uint64_t)SC03E_AUDIO_SR) / fTicksPerSec)
            : total_frames;
        uint64_t want = target_frames + 128ULL;
        if (total_frames + SC03E_AUDIO_RING_FRAMES < want) {
            uint64_t skip = want - total_frames;
            rd_idx = (rd_idx + (uint32_t)(skip % SC03E_AUDIO_RING_FRAMES)) % SC03E_AUDIO_RING_FRAMES;
            total_frames = want;
        }
        while (fRunning && total_frames < want) {
            uint32_t todo = (uint32_t)(want - total_frames);
            uint32_t contig = SC03E_AUDIO_RING_FRAMES - rd_idx;
            if (todo > contig) todo = contig;
            if (todo > 64U) todo = 64U;
            uint32_t n = sc03e_i2s0_push_frames(&fOutRing[rd_idx], todo);
            if (!n) break;
            rd_idx += n;
            total_frames += n;
            if (rd_idx >= SC03E_AUDIO_RING_FRAMES) {
                rd_idx -= SC03E_AUDIO_RING_FRAMES;
                if (fStatus) {
                    uint64_t z_sample = (total_frames / SC03E_AUDIO_RING_FRAMES) * SC03E_AUDIO_RING_FRAMES;
                    uint64_t fifo_f = (uint64_t)sc03e_i2s0_tx_count();
                    uint64_t z_host = mach_absolute_time() + (fifo_f * fTicksPerSec) / (uint64_t)SC03E_AUDIO_SR;
                    start_host = z_host - (z_sample * fTicksPerSec) / (uint64_t)SC03E_AUDIO_SR;
                    __asm__ volatile("dmb sy" ::: "memory");
                    fStatus->sample_time = z_sample;
                    fStatus->host_time = z_host;
                    __asm__ volatile("dmb sy" ::: "memory");
                }
            }
        }
        IOLockUnlock(fLock);
        (clock_delay_until)(mach_absolute_time() + fStepTicks);
    }
}

IOReturn IOAudio2Device::startIO(void)
{
    IOLockLock(fLock);
    if (!fThreadStarted) {
        thread_t th = THREAD_NULL;
        if (kernel_thread_start(pumpEntry, this, &th) == KERN_SUCCESS) {
            if (th != THREAD_NULL) {
                thread_time_constraint_policy_data_t pol;
                pol.period = (uint32_t)fStepTicks;
                pol.computation = (uint32_t)(fStepTicks / 15U);
                pol.constraint = (uint32_t)(fStepTicks / 2U);
                pol.preemptible = 1;
                (void)thread_policy_set(th, THREAD_TIME_CONSTRAINT_POLICY,
                    (thread_policy_t)&pol, THREAD_TIME_CONSTRAINT_POLICY_COUNT);
                thread_deallocate(th);
            }
            fThreadStarted = 1;
        }
    }
    fSeed++;
    uint64_t t0 = mach_absolute_time();
    fStartHost = t0;
    if (fStatus) {
        fStatus->sample_time = 0ULL;
        fStatus->host_time = t0;
        fStatus->seed = fSeed;
        fStatus->reserved[0] = 0ULL;
        fStatus->reserved[1] = 0ULL;
        __asm__ volatile("dmb sy" ::: "memory");
    }
    fRunning = 1;
    sc03e_audio_diag_info.running = 1U;
    sc03e_audio_diag_info.start_cnt++;
    IOLockWakeup(fLock, (void *)&fRunning, false);
    IOLockUnlock(fLock);

    setProperty("is running", 1U, 32);
    (void)sc03e_audio_set_volume(fMuted ? 0U : fVolume);
    return kIOReturnSuccess;
}

IOReturn IOAudio2Device::stopIO(void)
{
    IOLockLock(fLock);
    fRunning = 0;
    sc03e_audio_diag_info.running = 0U;
    sc03e_i2s0_set_active(0);
    IOLockUnlock(fLock);
    setProperty("is running", (unsigned long long)0U, 32);
    return kIOReturnSuccess;
}

IOReturn IOAudio2Device::setControlValue(uint32_t cid, uint32_t val, uint32_t *outVal)
{
    IOLockLock(fLock);
    sc03e_audio_diag_info.ctrl_sets++;
    sc03e_audio_diag_info.last_cid = cid;
    sc03e_audio_diag_info.last_val = val;
    sc03e_audio_diag_info.hist[sc03e_audio_diag_info.hist_idx & 7U] =
        ((cid & 0xFFFFU) << 16) | (val & 0xFFFFU);
    sc03e_audio_diag_info.hist_idx++;
    if (cid == 305U || cid == 306U || cid == 308U || cid == 311U || cid == 313U) {
        if (val > 100U) val = 100U;
        fVolume = (uint8_t)val;
        (void)sc03e_audio_set_volume(fMuted ? 0U : fVolume);
    } else if (cid == 303U || cid == 304U || cid == 307U || cid == 309U || cid == 312U || cid == 314U) {
        fMuted = val ? 1U : 0U;
        val = fMuted;
        (void)sc03e_audio_set_volume(fMuted ? 0U : fVolume);
    }
    IOLockUnlock(fLock);
    /* Reflect updated control value in IORegistry "controls" array */
    OSObject *prop = copyProperty("controls");
    OSArray *ctrls = OSDynamicCast(OSArray, prop);
    if (ctrls) {
        unsigned int n = ctrls->getCount();
        for (unsigned int i = 0; i < n; i++) {
            OSDictionary *d = OSDynamicCast(OSDictionary, ctrls->getObject(i));
            if (!d) continue;
            OSNumber *idNum = OSDynamicCast(OSNumber, d->getObject("control ID"));
            if (idNum && idNum->unsigned32BitValue() == cid) {
                dictSetU32(d, "value", val);
                break;
            }
        }
    }
    if (prop) prop->release();
    if (outVal) *outVal = val;
    return kIOReturnSuccess;
}

IOReturn IOAudio2Device::mapMemory(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory)
{
    if (!options || !memory) return kIOReturnBadArgument;
    IOBufferMemoryDescriptor *md = 0;
    if (type == 0U) {
        md = fStatusMD;
    } else if (type == 0x10000001U || type == 1U) {
        md = fOutMD;
    } else if (type == 0x10000002U || type == 2U) {
        md = fInMD;
    }
    if (!md) return kIOReturnBadArgument;
    md->retain();
    *options = 0;
    *memory = md;
    return kIOReturnSuccess;
}

IOReturn IOAudio2Device::newUserClient(task_t owningTask, void *securityID,
    UInt32 type, OSDictionary *properties, IOUserClient **handler)
{
    if (!handler) return kIOReturnBadArgument;
    *handler = 0;
    IOAudio2DeviceUserClient *uc = new IOAudio2DeviceUserClient;
    if (!uc) return kIOReturnNoMemory;
    if (!uc->initWithTask(owningTask, securityID, type, properties)) {
        uc->release();
        return kIOReturnNoMemory;
    }
    if (!uc->attach(this)) {
        uc->release();
        return kIOReturnError;
    }
    if (!uc->start(this)) {
        uc->detach(this);
        uc->release();
        return kIOReturnError;
    }
    sc03e_audio_diag_info.clients++;
    *handler = uc;
    return kIOReturnSuccess;
}

/* --- IOAudio2DeviceUserClient ---------------------------------------------- */

bool IOAudio2DeviceUserClient::initWithTask(task_t owningTask, void *securityID,
    UInt32 type, OSDictionary *properties)
{
    fDevice = 0;
    fNotifyPort = MACH_PORT_NULL;
    return IOUserClient::initWithTask(owningTask, securityID, type, properties);
}

bool IOAudio2DeviceUserClient::start(IOService *provider)
{
    if (!IOUserClient::start(provider)) return false;
    fDevice = OSDynamicCast(IOAudio2Device, provider);
    return fDevice != 0;
}

void IOAudio2DeviceUserClient::free(void)
{
    if (fNotifyPort != MACH_PORT_NULL) {
        releaseNotificationPort(fNotifyPort);
        fNotifyPort = MACH_PORT_NULL;
    }
    fDevice = 0;
    IOUserClient::free();
}

IOReturn IOAudio2DeviceUserClient::clientClose(void)
{
    if (fDevice) {
        (void)fDevice->stopIO();
        fDevice = 0;
    }
    terminate();
    return kIOReturnSuccess;
}

IOReturn IOAudio2DeviceUserClient::clientDied(void)
{
    return clientClose();
}

IOReturn IOAudio2DeviceUserClient::registerNotificationPort(mach_port_t port,
    UInt32 type, io_user_reference_t refCon)
{
    (void)type; (void)refCon;
    if (fNotifyPort != MACH_PORT_NULL)
        releaseNotificationPort(fNotifyPort);
    fNotifyPort = port;
    return kIOReturnSuccess;
}

IOReturn IOAudio2DeviceUserClient::registerNotificationPort(mach_port_t port,
    UInt32 type, UInt32 refCon)
{
    return registerNotificationPort(port, type, (io_user_reference_t)refCon);
}

IOReturn IOAudio2DeviceUserClient::clientMemoryForType(UInt32 type,
    IOOptionBits *options, IOMemoryDescriptor **memory)
{
    if (!fDevice) return kIOReturnNotAttached;
    return fDevice->mapMemory(type, options, memory);
}

IOReturn IOAudio2DeviceUserClient::externalMethod(uint32_t selector,
    IOExternalMethodArguments *args, IOExternalMethodDispatch *, OSObject *, void *)
{
    if (!fDevice || !args) return kIOReturnBadArgument;
    sc03e_audio_diag_info.last_sel = selector;
    switch (selector) {
    case 0: /* SetIsRunning(true) -> StartIO */
        return fDevice->startIO();
    case 1: /* SetIsRunning(false) -> StopIO */
        return fDevice->stopIO();
    case 2: /* SetControlValue(controlID, value) -> outValue */
        if (args->scalarInputCount >= 2U && args->scalarInput) {
            uint32_t outVal = (uint32_t)args->scalarInput[1];
            IOReturn r = fDevice->setControlValue((uint32_t)args->scalarInput[0],
                (uint32_t)args->scalarInput[1], &outVal);
            if (args->scalarOutputCount >= 1U && args->scalarOutput) {
                args->scalarOutput[0] = (uint64_t)outVal;
                args->scalarOutputCount = 1U;
            }
            return r;
        }
        return kIOReturnBadArgument;
    case 4: /* SetNominalSampleRate */
    case 5: /* SetStreamCurrentFormat */
    case 7: /* ExchangeData */
    case 9: /* MoveBlockControlData */
        return kIOReturnSuccess;
    case 8: /* SetMultiControlValue: array of { uint32_t controlID; uint32_t value; } */
        sc03e_audio_diag_info.multi_sets++;
        if (args->structureInput && args->structureInputSize >= 8U) {
            const uint32_t *inPairs = (const uint32_t *)args->structureInput;
            uint32_t *outPairs = (args->structureOutput &&
                args->structureOutputSize >= args->structureInputSize)
                ? (uint32_t *)args->structureOutput : 0;
            uint32_t cnt = (uint32_t)(args->structureInputSize / 8U);
            for (uint32_t i = 0; i < cnt; i++) {
                uint32_t cid = inPairs[i * 2U];
                uint32_t val = inPairs[i * 2U + 1U];
                uint32_t outVal = val;
                (void)fDevice->setControlValue(cid, val, &outVal);
                if (outPairs) {
                    outPairs[i * 2U] = cid;
                    outPairs[i * 2U + 1U] = outVal;
                }
            }
            if (outPairs)
                args->structureOutputSize = args->structureInputSize;
        }
        return kIOReturnSuccess;
    default:
        return kIOReturnSuccess;
    }
}

void ios7sc03e_register_audio(IOService *platform)
{
    if (!platform) return;
    IOAudio2Device *dev = new IOAudio2Device;
    if (!dev) return;
    if (dev->init() && dev->attach(platform)) {
        if (!dev->start(platform))
            dev->detach(platform);
    }
    dev->release();
}

#endif /* BOARD_CONFIG_EXYNOS4412_SC03E */
