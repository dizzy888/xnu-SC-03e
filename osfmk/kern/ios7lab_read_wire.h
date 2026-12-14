/* Native iOS7 MIG4804 (mach_vm_read) 64->32 request adapter over ARM32 backend. */
#ifndef IOS7LAB_READ_WIRE_H
#define IOS7LAB_READ_WIRE_H
static int ios7lab_vm_read_request32(unsigned char *message, size_t length)
{
    uint32_t msgh_bits, msgh_size, msgh_id, addr_hi, size_lo, size_hi;
    if (length != 48)
        return 0;
    memcpy(&msgh_bits, message + 0, sizeof(msgh_bits));
    memcpy(&msgh_size, message + 4, sizeof(msgh_size));
    memcpy(&msgh_id, message + 20, sizeof(msgh_id));
    if ((msgh_bits & 0x80000000U) || msgh_size != 48 || msgh_id != 4804)
        return 0;
    memcpy(&addr_hi, message + 36, sizeof(addr_hi));
    memcpy(&size_lo, message + 40, sizeof(size_lo));
    memcpy(&size_hi, message + 44, sizeof(size_hi));
    if (addr_hi != 0 || size_hi != 0)
        return 0;
    memcpy(message + 36, &size_lo, sizeof(size_lo));
    memset(message + 40, 0, 8);
    msgh_size = 40;
    memcpy(message + 4, &msgh_size, sizeof(msgh_size));
    return 1;
}
#endif
