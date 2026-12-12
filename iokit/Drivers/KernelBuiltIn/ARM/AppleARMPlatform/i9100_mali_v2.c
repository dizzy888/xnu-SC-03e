/*
 * Mali-400 MP4 (Utgard) v2 freestanding C99 core:
 * - Dynamic 2-level MMU page-table manager + L2/5xMMU hardware sequences
 * - Full-size (up to 480x800+) PLBU/PP tile stream & register builder
 * - Refcounted BO + fence lifecycle with STOP_BUS quarantine protection
 */

#include "i9100_mali_v2.h"
#include "i9100_mali.h"
#include "i9100_mali_gl_driver_blob.h"

static const unsigned k_mmu_base[I9100_MALI_MAX_MMU] = {
    0x3000U, 0x4000U, 0x5000U, 0x6000U, 0x7000U
};

static int wait_bits(const struct i9100_mali_gpu_io *io, unsigned off,
                     uint32_t mask, uint32_t expected, unsigned attempts)
{
    for (unsigned n = 0; n < attempts; n++) {
        if ((io->read(io->cookie, off) & mask) == expected)
            return 1;
        io->delay_us(io->cookie, 10U);
    }
    return 0;
}

/* ========================= 1. 2-Level MMU VM ========================= */

int i9100_mali_vm_init(struct i9100_mali_vm *vm,
                       volatile uint32_t *pd_cpu, uint32_t pd_pa,
                       volatile uint32_t *const *pt_cpus, const uint32_t *pt_pas,
                       uint32_t pt_count)
{
    if (!vm || !pd_cpu || !pd_pa || (pd_pa & 0xFFFU) || !pt_cpus || !pt_pas ||
        !pt_count || pt_count > I9100_MALI_MAX_PT_SLOTS)
        return I9100_MALI_ERR_INVAL;

    for (uint32_t i = 0; i < I9100_MALI_PT_ENTRIES; i++)
        pd_cpu[i] = 0U;

    vm->pd_cpu = pd_cpu;
    vm->pd_pa = pd_pa;
    vm->pt_pool_count = pt_count;
    vm->total_mapped_pages = 0U;

    for (uint32_t i = 0; i < I9100_MALI_MAX_PT_SLOTS; i++) {
        vm->pt_pool[i].cpu = 0;
        vm->pt_pool[i].pa = 0U;
        vm->pt_pool[i].pde_index = 0U;
        vm->pt_pool[i].mapped_pages = 0U;
        vm->pt_pool[i].in_use = 0U;
    }

    for (uint32_t i = 0; i < pt_count; i++) {
        if (!pt_cpus[i] || !pt_pas[i] || (pt_pas[i] & 0xFFFU))
            return I9100_MALI_ERR_INVAL;
        for (uint32_t j = 0; j < I9100_MALI_PT_ENTRIES; j++)
            pt_cpus[i][j] = 0U;
        vm->pt_pool[i].cpu = pt_cpus[i];
        vm->pt_pool[i].pa = pt_pas[i];
    }

    return I9100_MALI_OK;
}

static struct i9100_mali_pt_slot *find_pt_slot(struct i9100_mali_vm *vm, uint16_t pde)
{
    for (uint32_t i = 0; i < vm->pt_pool_count; i++) {
        if (vm->pt_pool[i].in_use && vm->pt_pool[i].pde_index == pde)
            return &vm->pt_pool[i];
    }
    return 0;
}

static struct i9100_mali_pt_slot *alloc_pt_slot(struct i9100_mali_vm *vm, uint16_t pde)
{
    for (uint32_t i = 0; i < vm->pt_pool_count; i++) {
        if (!vm->pt_pool[i].in_use) {
            for (uint32_t j = 0; j < I9100_MALI_PT_ENTRIES; j++)
                vm->pt_pool[i].cpu[j] = 0U;
            vm->pt_pool[i].pde_index = pde;
            vm->pt_pool[i].mapped_pages = 0U;
            vm->pt_pool[i].in_use = 1U;
            vm->pd_cpu[pde] = vm->pt_pool[i].pa | I9100_MALI_VM_PRESENT;
            return &vm->pt_pool[i];
        }
    }
    return 0;
}

int i9100_mali_vm_map_pages(struct i9100_mali_vm *vm, uint32_t va,
                            const uint32_t *page_pas, uint32_t page_count,
                            uint32_t flags)
{
    if (!vm || !vm->pd_cpu || !page_pas || !page_count)
        return I9100_MALI_ERR_INVAL;
    if ((va & 0xFFFU) || !va)
        return I9100_MALI_ERR_INVAL;
    if ((flags & ~I9100_MALI_VM_FLAG_MASK) || !(flags & I9100_MALI_VM_PRESENT))
        return I9100_MALI_ERR_INVAL;
    uint64_t end_va = (uint64_t)va + (uint64_t)page_count * I9100_MALI_PAGE_SIZE;
    if (end_va > 0x100000000ULL)
        return I9100_MALI_ERR_INVAL;

    uint32_t needed_pts = 0U;
    uint32_t last_new_pde = 0xFFFFFFFFU;
    for (uint32_t i = 0; i < page_count; i++) {
        uint32_t pa = page_pas[i];
        if (!pa || (pa & 0xFFFU))
            return I9100_MALI_ERR_INVAL;
        uint32_t cur_va = va + i * I9100_MALI_PAGE_SIZE;
        uint16_t pde = (uint16_t)(cur_va >> I9100_MALI_PD_SHIFT);
        uint16_t pte = (uint16_t)((cur_va >> I9100_MALI_PAGE_SHIFT) & 0x3FFU);
        struct i9100_mali_pt_slot *slot = find_pt_slot(vm, pde);
        if (slot) {
            if (slot->cpu[pte] & I9100_MALI_VM_PRESENT)
                return I9100_MALI_ERR_OVERLAP;
        } else if (pde != last_new_pde) {
            needed_pts++;
            last_new_pde = pde;
        }
    }

    uint32_t free_pts = 0U;
    for (uint32_t i = 0; i < vm->pt_pool_count; i++) {
        if (!vm->pt_pool[i].in_use)
            free_pts++;
    }
    if (needed_pts > free_pts)
        return I9100_MALI_ERR_NOMEM;

    for (uint32_t i = 0; i < page_count; i++) {
        uint32_t cur_va = va + i * I9100_MALI_PAGE_SIZE;
        uint16_t pde = (uint16_t)(cur_va >> I9100_MALI_PD_SHIFT);
        uint16_t pte = (uint16_t)((cur_va >> I9100_MALI_PAGE_SHIFT) & 0x3FFU);
        struct i9100_mali_pt_slot *slot = find_pt_slot(vm, pde);
        if (!slot)
            slot = alloc_pt_slot(vm, pde);
        slot->cpu[pte] = (page_pas[i] & 0xFFFFF000U) | (flags & I9100_MALI_VM_FLAG_MASK);
        slot->mapped_pages++;
        vm->total_mapped_pages++;
    }

    return I9100_MALI_OK;
}

int i9100_mali_vm_unmap_pages(struct i9100_mali_vm *vm, uint32_t va,
                              uint32_t page_count)
{
    if (!vm || !vm->pd_cpu || !page_count || (va & 0xFFFU) || !va)
        return I9100_MALI_ERR_INVAL;
    uint64_t end_va = (uint64_t)va + (uint64_t)page_count * I9100_MALI_PAGE_SIZE;
    if (end_va > 0x100000000ULL)
        return I9100_MALI_ERR_INVAL;

    for (uint32_t i = 0; i < page_count; i++) {
        uint32_t cur_va = va + i * I9100_MALI_PAGE_SIZE;
        uint16_t pde = (uint16_t)(cur_va >> I9100_MALI_PD_SHIFT);
        uint16_t pte = (uint16_t)((cur_va >> I9100_MALI_PAGE_SHIFT) & 0x3FFU);
        struct i9100_mali_pt_slot *slot = find_pt_slot(vm, pde);
        if (!slot || !(slot->cpu[pte] & I9100_MALI_VM_PRESENT))
            return I9100_MALI_ERR_NOT_FOUND;
    }

    for (uint32_t i = 0; i < page_count; i++) {
        uint32_t cur_va = va + i * I9100_MALI_PAGE_SIZE;
        uint16_t pde = (uint16_t)(cur_va >> I9100_MALI_PD_SHIFT);
        uint16_t pte = (uint16_t)((cur_va >> I9100_MALI_PAGE_SHIFT) & 0x3FFU);
        struct i9100_mali_pt_slot *slot = find_pt_slot(vm, pde);
        slot->cpu[pte] = 0U;
        slot->mapped_pages--;
        vm->total_mapped_pages--;
        if (slot->mapped_pages == 0U) {
            vm->pd_cpu[pde] = 0U;
            slot->in_use = 0U;
            slot->pde_index = 0U;
        }
    }

    return I9100_MALI_OK;
}

int i9100_mali_vm_translate(const struct i9100_mali_vm *vm, uint32_t va,
                            uint32_t *out_pa, uint32_t *out_flags)
{
    if (!vm || !vm->pd_cpu)
        return I9100_MALI_ERR_INVAL;
    uint16_t pde = (uint16_t)(va >> I9100_MALI_PD_SHIFT);
    uint16_t pte = (uint16_t)((va >> I9100_MALI_PAGE_SHIFT) & 0x3FFU);
    uint32_t pd_entry = vm->pd_cpu[pde];
    if (!(pd_entry & I9100_MALI_VM_PRESENT))
        return I9100_MALI_ERR_NOT_FOUND;

    const struct i9100_mali_pt_slot *slot = 0;
    for (uint32_t i = 0; i < vm->pt_pool_count; i++) {
        if (vm->pt_pool[i].in_use && vm->pt_pool[i].pde_index == pde) {
            slot = &vm->pt_pool[i];
            break;
        }
    }
    if (!slot || (pd_entry & 0xFFFFF000U) != slot->pa)
        return I9100_MALI_ERR_NOT_FOUND;

    uint32_t entry = slot->cpu[pte];
    if (!(entry & I9100_MALI_VM_PRESENT))
        return I9100_MALI_ERR_NOT_FOUND;

    if (out_pa)
        *out_pa = (entry & 0xFFFFF000U) | (va & 0xFFFU);
    if (out_flags)
        *out_flags = entry & I9100_MALI_VM_FLAG_MASK;
    return I9100_MALI_OK;
}

/* ===================== 2. L2 + 5xMMU Hardware Ops ===================== */

int i9100_mali_hw_l2_flush(const struct i9100_mali_gpu_io *io)
{
    if (!io || !io->read || !io->write || !io->delay_us || !io->barrier)
        return I9100_MALI_ERR_INVAL;
    io->write(io->cookie, I9100_MALI_L2_COMMAND, I9100_MALI_L2_CLEAR_ALL);
    if (!wait_bits(io, I9100_MALI_L2_STATUS, 1U, 0U, 100U))
        return I9100_MALI_ERR_L2_TIMEOUT;
    return I9100_MALI_OK;
}

int i9100_mali_hw_mmu_init_all(const struct i9100_mali_gpu_io *io, uint32_t pd_pa)
{
    if (!io || !io->read || !io->write || !io->delay_us || !io->barrier ||
        !pd_pa || (pd_pa & 0xFFFU))
        return I9100_MALI_ERR_INVAL;

    io->barrier(io->cookie);
    for (unsigned i = 0; i < I9100_MALI_MAX_MMU; i++) {
        unsigned base = k_mmu_base[i];
        io->write(io->cookie, base + I9100_MALI_MMU_INT_MASK, 0U);
        io->write(io->cookie, base + I9100_MALI_MMU_COMMAND, I9100_MALI_MMU_CMD_HARD_RESET);
        if (!wait_bits(io, base + I9100_MALI_MMU_DTE_ADDR, 0xFFFFF000U, 0U, 100U))
            return I9100_MALI_ERR_MMU_TIMEOUT;
        io->write(io->cookie, base + I9100_MALI_MMU_INT_CLEAR, 3U);
        io->write(io->cookie, base + I9100_MALI_MMU_DTE_ADDR, pd_pa);
        io->write(io->cookie, base + I9100_MALI_MMU_COMMAND, I9100_MALI_MMU_CMD_ENABLE_PAGING);
        if (!wait_bits(io, base + I9100_MALI_MMU_STATUS,
                       I9100_MALI_MMU_STAT_PAGING_ENABLED,
                       I9100_MALI_MMU_STAT_PAGING_ENABLED, 100U))
            return I9100_MALI_ERR_MMU_TIMEOUT;
    }
    return I9100_MALI_OK;
}

int i9100_mali_hw_mmu_switch_all(const struct i9100_mali_gpu_io *io, uint32_t pd_pa)
{
    if (!io || !io->read || !io->write || !io->delay_us || !io->barrier ||
        !pd_pa || (pd_pa & 0xFFFU))
        return I9100_MALI_ERR_INVAL;

    io->barrier(io->cookie);
    int err = i9100_mali_hw_l2_flush(io);
    if (err != I9100_MALI_OK)
        return err;

    for (unsigned i = 0; i < I9100_MALI_MAX_MMU; i++) {
        unsigned base = k_mmu_base[i];
        io->write(io->cookie, base + I9100_MALI_MMU_COMMAND, I9100_MALI_MMU_CMD_ENABLE_STALL);
        if (!wait_bits(io, base + I9100_MALI_MMU_STATUS,
                       I9100_MALI_MMU_STAT_STALL_ACTIVE,
                       I9100_MALI_MMU_STAT_STALL_ACTIVE, 100U))
            return I9100_MALI_ERR_MMU_TIMEOUT;

        io->write(io->cookie, base + I9100_MALI_MMU_DTE_ADDR, pd_pa);
        io->write(io->cookie, base + I9100_MALI_MMU_COMMAND, I9100_MALI_MMU_CMD_ZAP_CACHE);
        io->write(io->cookie, base + I9100_MALI_MMU_COMMAND, I9100_MALI_MMU_CMD_DISABLE_STALL);
        if (!wait_bits(io, base + I9100_MALI_MMU_STATUS,
                       I9100_MALI_MMU_STAT_STALL_ACTIVE, 0U, 100U))
            return I9100_MALI_ERR_MMU_TIMEOUT;
    }
    return I9100_MALI_OK;
}

unsigned i9100_mali_hw_mmu_fault_mask(const struct i9100_mali_gpu_io *io,
                                      uint32_t fault_addrs[I9100_MALI_MAX_MMU])
{
    unsigned mask = 0U;
    if (!io || !io->read)
        return 0U;
    for (unsigned i = 0; i < I9100_MALI_MAX_MMU; i++) {
        unsigned base = k_mmu_base[i];
        uint32_t stat = io->read(io->cookie, base + I9100_MALI_MMU_STATUS);
        uint32_t raw = io->read(io->cookie, base + I9100_MALI_MMU_INT_RAWSTAT);
        if ((stat & I9100_MALI_MMU_STAT_FAULT_ACTIVE) || raw) {
            mask |= (1U << i);
            if (fault_addrs)
                fault_addrs[i] = io->read(io->cookie, base + I9100_MALI_MMU_PAGE_FAULT_ADDR);
        } else if (fault_addrs) {
            fault_addrs[i] = 0U;
        }
    }
    return mask;
}

int i9100_mali_hw_mmu_recover_all(const struct i9100_mali_gpu_io *io, uint32_t empty_pd_pa)
{
    if (!io || !io->read || !io->write || !io->delay_us || !io->barrier ||
        !empty_pd_pa || (empty_pd_pa & 0xFFFU))
        return I9100_MALI_ERR_INVAL;

    int err = i9100_mali_hw_l2_flush(io);
    if (err != I9100_MALI_OK)
        return err;
    return i9100_mali_hw_mmu_init_all(io, empty_pd_pa);
}

/* =================== 3. Full-Size PLBU & PP Builder =================== */

static uint32_t align_up(uint32_t v, uint32_t a)
{
    return (v + a - 1U) & ~(a - 1U);
}

int i9100_mali_calc_fb_info(uint32_t width, uint32_t height, uint32_t stride,
                            uint32_t plb_max_blk, struct i9100_mali_fb_info *out)
{
    if (!out || !width || !height || width > I9100_MALI_MAX_WIDTH ||
        height > I9100_MALI_MAX_HEIGHT)
        return I9100_MALI_ERR_INVAL;
    if (stride < width * 4U || (stride & 7U) != 0U)
        return I9100_MALI_ERR_INVAL;
    if (!plb_max_blk)
        plb_max_blk = I9100_MALI_PLB_MAX_BLK;

    uint32_t tw = align_up(width, 16U) >> 4;
    uint32_t th = align_up(height, 16U) >> 4;
    uint32_t bw = tw;
    uint32_t bh = th;
    uint32_t sw = 0U;
    uint32_t sh = 0U;

    while ((bw * bh) > plb_max_blk || bw > 0xFFU || bh > 0xFFU) {
        if (bw >= bh || bw > 0xFFU) {
            bw = (bw + 1U) >> 1;
            sw++;
        } else {
            bh = (bh + 1U) >> 1;
            sh++;
        }
    }

    uint32_t smin = sw < sh ? sw : sh;
    if (smin > 2U)
        smin = 2U;

    out->width = width;
    out->height = height;
    out->stride = stride;
    out->tiled_w = tw;
    out->tiled_h = th;
    out->shift_w = sw;
    out->shift_h = sh;
    out->shift_min = smin;
    out->block_w = bw;
    out->block_h = bh;
    out->block_num = bw * bh;
    out->plb_bytes = out->block_num * I9100_MALI_PLB_BLK_SIZE;
    out->gp_stream_bytes = out->block_num * 4U;
    return I9100_MALI_OK;
}

static void hilbert_rotate(uint32_t n, uint32_t *x, uint32_t *y, uint32_t rx, uint32_t ry)
{
    if (ry == 0U) {
        if (rx == 1U) {
            *x = n - 1U - *x;
            *y = n - 1U - *y;
        }
        uint32_t t = *x;
        *x = *y;
        *y = t;
    }
}

static void hilbert_coords(uint32_t n, uint32_t d, uint32_t *x, uint32_t *y)
{
    uint32_t t = d;
    *x = 0U;
    *y = 0U;
    for (uint32_t s = 1U; s < n; s <<= 1) {
        uint32_t rx = 1U & (t >> 1);
        uint32_t ry = 1U & (t ^ rx);
        hilbert_rotate(s, x, y, rx, ry);
        *x += rx * s;
        *y += ry * s;
        t >>= 2;
    }
}

uint32_t i9100_mali_pp_stream_size(uint32_t num_pp, uint32_t tiled_w, uint32_t tiled_h,
                                   uint32_t offsets[I9100_MALI_MAX_PP])
{
    if (!num_pp || num_pp > I9100_MALI_MAX_PP)
        return 0U;
    uint32_t tiles = tiled_w * tiled_h;
    uint32_t delta = (tiles / num_pp) * 16U + 16U;
    uint32_t remain = tiles % num_pp;
    uint32_t offset = 0U;

    for (uint32_t i = 0; i < I9100_MALI_MAX_PP; i++) {
        if (offsets)
            offsets[i] = (i < num_pp) ? offset : 0U;
        if (i < num_pp) {
            offset += delta;
            if (remain) {
                offset += 16U;
                remain--;
            }
            offset = align_up(offset, 0x20U);
        }
    }
    return offset;
}

int i9100_mali_build_pp_streams(const struct i9100_mali_fb_info *fb,
                                uint32_t num_pp, uint32_t plb_va,
                                uint32_t *stream_buf, uint32_t buf_bytes,
                                uint32_t out_offsets[I9100_MALI_MAX_PP],
                                uint32_t out_word_counts[I9100_MALI_MAX_PP])
{
    if (!fb || !num_pp || num_pp > I9100_MALI_MAX_PP || !stream_buf || (plb_va & 0x3FU))
        return I9100_MALI_ERR_INVAL;

    uint32_t offsets[I9100_MALI_MAX_PP] = {0};
    uint32_t needed = i9100_mali_pp_stream_size(num_pp, fb->tiled_w, fb->tiled_h, offsets);
    if (!needed || buf_bytes < needed)
        return I9100_MALI_ERR_NOMEM;

    for (uint32_t i = 0; i < needed / 4U; i++)
        stream_buf[i] = 0U;

    uint32_t max_dim = fb->tiled_w > fb->tiled_h ? fb->tiled_w : fb->tiled_h;
    uint32_t pow2 = 1U;
    while (pow2 < max_dim)
        pow2 <<= 1;
    uint32_t total_hilbert = pow2 * pow2;

    uint32_t si[I9100_MALI_MAX_PP] = {0};
    uint32_t tile_idx = 0U;

    for (uint32_t i = 0; i < total_hilbert; i++) {
        uint32_t x = 0U, y = 0U;
        hilbert_coords(pow2, i, &x, &y);
        if (x < fb->tiled_w && y < fb->tiled_h) {
            uint32_t pp = tile_idx % num_pp;
            uint32_t blk_off = ((y >> fb->shift_h) * fb->block_w + (x >> fb->shift_w)) *
                               I9100_MALI_PLB_BLK_SIZE;
            uint32_t tile_plb_va = plb_va + blk_off;
            uint32_t *dst = stream_buf + (offsets[pp] / 4U);

            dst[si[pp]++] = 0U;
            dst[si[pp]++] = 0xB8000000U | x | (y << 8);
            dst[si[pp]++] = 0xE0000002U | ((tile_plb_va >> 3) & ~0xE0000003U);
            dst[si[pp]++] = 0xB0000000U;
            tile_idx++;
        }
    }

    for (uint32_t pp = 0; pp < num_pp; pp++) {
        uint32_t *dst = stream_buf + (offsets[pp] / 4U);
        dst[si[pp]++] = 0U;
        dst[si[pp]++] = 0xBC000000U;
        dst[si[pp]++] = 0U;
        dst[si[pp]++] = 0U;
    }

    for (uint32_t i = 0; i < I9100_MALI_MAX_PP; i++) {
        if (out_offsets)
            out_offsets[i] = offsets[i];
        if (out_word_counts)
            out_word_counts[i] = si[i];
    }
    return I9100_MALI_OK;
}

int i9100_mali_build_plbu_head(const struct i9100_mali_fb_info *fb,
                               uint32_t gp_stream_va,
                               uint32_t *out_words, uint32_t max_words,
                               uint32_t *out_count)
{
    if (!fb || !out_words || max_words < 10U || (gp_stream_va & 0x3FU))
        return I9100_MALI_ERR_INVAL;
    if (!fb->block_num || fb->block_w > 0xFFU || fb->block_h > 0xFFU)
        return I9100_MALI_ERR_INVAL;

    uint32_t i = 0U;
    out_words[i++] = 0x00000200U;
    out_words[i++] = 0x1000010BU;
    out_words[i++] = (fb->shift_min << 28) | (fb->shift_h << 16) | fb->shift_w;
    out_words[i++] = 0x1000010CU;
    out_words[i++] = ((fb->tiled_w - 1U) << 24) | ((fb->tiled_h - 1U) << 8);
    out_words[i++] = 0x10000109U;
    out_words[i++] = fb->block_w & 0xFFU;
    out_words[i++] = 0x30000000U;
    out_words[i++] = gp_stream_va;
    out_words[i++] = 0x28000000U | (fb->block_num - 1U) | 1U;

    if (out_count)
        *out_count = i;
    return I9100_MALI_OK;
}

int i9100_mali_pack_pp_frame(const struct i9100_mali_fb_info *fb,
                             uint32_t pp_stream_va, uint32_t clear_rsw_va,
                             uint32_t stack_va, uint32_t stack_size,
                             uint32_t clear_bgra, uint32_t target_va,
                             uint32_t frame_reg[23], uint32_t wb0_reg[12])
{
    if (!fb || !frame_reg || !wb0_reg || (pp_stream_va & 0x7U) ||
        (clear_rsw_va & 0x3FU) || (stack_va & 0x3FU) || (target_va & 0x7U))
        return I9100_MALI_ERR_INVAL;

    for (unsigned i = 0; i < 23U; i++)
        frame_reg[i] = 0U;
    for (unsigned i = 0; i < 12U; i++)
        wb0_reg[i] = 0U;

    uint32_t clear_rgba = (clear_bgra & 0xFF00FF00U) |
                          ((clear_bgra & 0xFFU) << 16) |
                          ((clear_bgra >> 16) & 0xFFU);

    frame_reg[0]  = pp_stream_va;
    frame_reg[1]  = clear_rsw_va;
    frame_reg[3]  = 2U;
    frame_reg[4]  = 0xFFFFFFU;
    frame_reg[6]  = clear_rgba;
    frame_reg[7]  = clear_rgba;
    frame_reg[8]  = clear_rgba;
    frame_reg[9]  = clear_rgba;
    frame_reg[10] = fb->width - 1U;
    frame_reg[11] = fb->height - 1U;
    frame_reg[12] = stack_va;
    frame_reg[13] = (stack_size << 16) | (stack_size & 0xFFFFU);
    frame_reg[16] = 1U;
    frame_reg[17] = fb->height * 2U - 1U;
    frame_reg[18] = 0x77U;
    frame_reg[19] = 1U;
    frame_reg[20] = (fb->shift_min << 28) | (fb->shift_h << 16) | fb->shift_w;
    frame_reg[21] = 0xE0CU;
    frame_reg[22] = 0x8888U;

    wb0_reg[0] = 2U;
    wb0_reg[1] = target_va;
    wb0_reg[2] = 3U;
    wb0_reg[4] = 0U;
    wb0_reg[5] = fb->stride / 8U;
    wb0_reg[6] = 0U;
    return I9100_MALI_OK;
}

/* ==================== 4. BO Handle & Fence Tracker ==================== */

void i9100_mali_bo_table_init(struct i9100_mali_bo_table *t)
{
    if (!t)
        return;
    for (uint32_t i = 0; i < I9100_MALI_MAX_BOS; i++) {
        t->bos[i].handle = 0U;
        t->bos[i].gpu_va = 0U;
        t->bos[i].page_count = 0U;
        t->bos[i].flags = 0U;
        t->bos[i].ref_count = 0U;
        t->bos[i].user_released = 0U;
        t->bos[i].quarantined = 0U;
        t->bos[i].in_use = 0U;
    }
    for (uint32_t i = 0; i < I9100_MALI_MAX_INFLIGHT; i++) {
        t->jobs[i].fence_seq = 0ULL;
        t->jobs[i].bo_count = 0U;
        t->jobs[i].active = 0U;
    }
    t->next_handle = 1U;
    t->next_fence = 1ULL;
    t->completed_fence = 0ULL;
    t->quarantined = 0U;
}

static struct i9100_mali_bo_entry *find_bo(struct i9100_mali_bo_table *t, uint32_t handle)
{
    if (!handle)
        return 0;
    for (uint32_t i = 0; i < I9100_MALI_MAX_BOS; i++) {
        if (t->bos[i].in_use && t->bos[i].handle == handle)
            return &t->bos[i];
    }
    return 0;
}

int i9100_mali_bo_register(struct i9100_mali_bo_table *t, struct i9100_mali_vm *vm,
                           uint32_t gpu_va, const uint32_t *page_pas,
                           uint32_t page_count, uint32_t flags,
                           uint32_t *out_handle)
{
    if (!t || !vm || !out_handle)
        return I9100_MALI_ERR_INVAL;
    if (t->quarantined)
        return I9100_MALI_ERR_QUARANTINED;

    struct i9100_mali_bo_entry *slot = 0;
    for (uint32_t i = 0; i < I9100_MALI_MAX_BOS; i++) {
        if (!t->bos[i].in_use) {
            slot = &t->bos[i];
            break;
        }
    }
    if (!slot)
        return I9100_MALI_ERR_NOMEM;

    int err = i9100_mali_vm_map_pages(vm, gpu_va, page_pas, page_count, flags);
    if (err != I9100_MALI_OK)
        return err;

    uint32_t h = t->next_handle++;
    if (!h)
        h = t->next_handle++;

    slot->handle = h;
    slot->gpu_va = gpu_va;
    slot->page_count = page_count;
    slot->flags = flags;
    slot->ref_count = 1U;
    slot->user_released = 0U;
    slot->quarantined = 0U;
    slot->in_use = 1U;
    *out_handle = h;
    return I9100_MALI_OK;
}

static int finalize_bo_if_dead(struct i9100_mali_bo_entry *bo, struct i9100_mali_vm *vm)
{
    if (bo->ref_count == 0U && !bo->quarantined) {
        (void)i9100_mali_vm_unmap_pages(vm, bo->gpu_va, bo->page_count);
        bo->in_use = 0U;
        bo->handle = 0U;
        return 1;
    }
    return 0;
}

int i9100_mali_bo_release(struct i9100_mali_bo_table *t, struct i9100_mali_vm *vm,
                          uint32_t handle, int *out_freed_now)
{
    if (!t || !vm)
        return I9100_MALI_ERR_INVAL;
    if (out_freed_now)
        *out_freed_now = 0;

    struct i9100_mali_bo_entry *bo = find_bo(t, handle);
    if (!bo || bo->user_released)
        return I9100_MALI_ERR_NOT_FOUND;

    bo->user_released = 1U;
    if (bo->ref_count > 0U)
        bo->ref_count--;

    if (t->quarantined) {
        bo->quarantined = 1U;
        return I9100_MALI_OK;
    }

    int freed = finalize_bo_if_dead(bo, vm);
    if (out_freed_now)
        *out_freed_now = freed;
    return I9100_MALI_OK;
}

int i9100_mali_job_begin(struct i9100_mali_bo_table *t,
                         const uint32_t *bo_handles, uint32_t bo_count,
                         uint64_t *out_fence)
{
    if (!t || !out_fence || !bo_handles || !bo_count || bo_count > I9100_MALI_MAX_JOB_BOS)
        return I9100_MALI_ERR_INVAL;
    if (t->quarantined)
        return I9100_MALI_ERR_QUARANTINED;

    struct i9100_mali_job_record *job = 0;
    for (uint32_t i = 0; i < I9100_MALI_MAX_INFLIGHT; i++) {
        if (!t->jobs[i].active) {
            job = &t->jobs[i];
            break;
        }
    }
    if (!job)
        return I9100_MALI_ERR_BUSY;

    for (uint32_t i = 0; i < bo_count; i++) {
        struct i9100_mali_bo_entry *bo = find_bo(t, bo_handles[i]);
        if (!bo || bo->user_released || bo->quarantined)
            return I9100_MALI_ERR_NOT_FOUND;
    }

    for (uint32_t i = 0; i < bo_count; i++) {
        struct i9100_mali_bo_entry *bo = find_bo(t, bo_handles[i]);
        bo->ref_count++;
        job->bo_handles[i] = bo_handles[i];
    }

    job->bo_count = bo_count;
    job->fence_seq = t->next_fence++;
    job->active = 1U;
    *out_fence = job->fence_seq;
    return I9100_MALI_OK;
}

int i9100_mali_job_complete(struct i9100_mali_bo_table *t, struct i9100_mali_vm *vm,
                            uint64_t fence_seq, int stop_bus_failed,
                            uint32_t *out_freed_count)
{
    if (!t || !vm || !fence_seq)
        return I9100_MALI_ERR_INVAL;
    if (out_freed_count)
        *out_freed_count = 0U;

    struct i9100_mali_job_record *job = 0;
    for (uint32_t i = 0; i < I9100_MALI_MAX_INFLIGHT; i++) {
        if (t->jobs[i].active && t->jobs[i].fence_seq == fence_seq) {
            job = &t->jobs[i];
            break;
        }
    }
    if (!job)
        return I9100_MALI_ERR_NOT_FOUND;

    if (stop_bus_failed) {
        t->quarantined = 1U;
        for (uint32_t i = 0; i < I9100_MALI_MAX_BOS; i++) {
            if (t->bos[i].in_use)
                t->bos[i].quarantined = 1U;
        }
        job->active = 0U;
        return I9100_MALI_ERR_QUARANTINED;
    }

    uint32_t freed = 0U;
    for (uint32_t i = 0; i < job->bo_count; i++) {
        struct i9100_mali_bo_entry *bo = find_bo(t, job->bo_handles[i]);
        if (bo && bo->ref_count > 0U) {
            bo->ref_count--;
            if (finalize_bo_if_dead(bo, vm))
                freed++;
        }
    }

    job->active = 0U;
    if (fence_seq > t->completed_fence)
        t->completed_fence = fence_seq;
    if (out_freed_count)
        *out_freed_count = freed;
    return I9100_MALI_OK;
}

/* ================= 5. Wave 37B-1 GL Shim Blob & Diag ================= */

volatile struct i9100_mali_gl_shim_diag i9100_mali_gl_shim_diag = {
    0U, 0U, 0U, 0U, 0U, 0U, I9100_MALI_GL_DRIVER_BLOB_SIZE, 0,
    0U, 0U, 0U, 0, 0, 0,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
    0U, 0U, 0, 0U, 0, 0U,
    0U, 0U, 0U, 0U
};

volatile struct i9100_mali_geom_diag i9100_mali_geom_diag = {
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0xFFFFFFFFU,
    0U, 0U, 0, 0, 0U, 0U, 0U, 0U,
    0U, 0xFFFFU, 0U, 0, 0U, 0U, 0U, 0U,
    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U
    , {{0}}, {{0}}, {{0}}
};

const uint8_t *i9100_mali_gl_shim_driver_blob(uint32_t *out_len)
{
    if (out_len)
        *out_len = I9100_MALI_GL_DRIVER_BLOB_SIZE;
    return i9100_mali_gl_driver_blob;
}

const char *i9100_mali_gl_shim_info_plist(uint32_t *out_len)
{
    if (out_len)
        *out_len = (uint32_t)(sizeof(i9100_mali_gl_driver_info_plist) - 1U);
    return i9100_mali_gl_driver_info_plist;
}

/* ================= 6. Wave 37B-1 Real 4-PP Hilbert Exec ============== */

#define V2_GPU     I9100_MALI_GPU
#define V2_CMU     I9100_MALI_CMU
#define V2_PMU     I9100_MALI_PMU
#define V2_SRC     0xC22CU
#define V2_DIV     0xC52CU
#define V2_DIVSTAT 0xC62CU
#define V2_GATE    0xC92CU
#define V2_DOMAIN  0x3C60U
#define V2_GP_ERR  ((1U<<2)|(1U<<5)|(1U<<6)|(1U<<9)|(1U<<10)|(1U<<11)|(1U<<13)|(1U<<14)|(7U<<20))
#define V2_PP_ERR  ((15U<<2)|(15U<<8))

static const unsigned k_v2_pp_base[I9100_MALI_MAX_PP] = {
    0x8000U, 0xA000U, 0xC000U, 0xE000U
};

static uint32_t v2_rd(const struct i9100_mali_io *io, unsigned r, unsigned o)
{
    return io->read(io->cookie, r, o);
}

static void v2_wr(const struct i9100_mali_io *io, unsigned r, unsigned o, uint32_t v)
{
    io->write(io->cookie, r, o, v);
}

static void v2_upd(const struct i9100_mali_io *io, unsigned r, unsigned o, uint32_t mask, uint32_t v)
{
    v2_wr(io, r, o, (v2_rd(io, r, o) & ~mask) | (v & mask));
}

static int v2_wait(const struct i9100_mali_io *io, unsigned r, unsigned o,
                   uint32_t mask, uint32_t val, unsigned attempts)
{
    for (unsigned n = 0; n < attempts; n++) {
        if ((v2_rd(io, r, o) & mask) == val)
            return 1;
        io->delay_us(io->cookie, 10U);
    }
    return 0;
}

static int v2_pmic_set(const struct i9100_mali_io *io, unsigned reg, uint8_t value)
{
    uint8_t check = 0;
    return io->pmic_write(io->cookie, reg, value) &&
           io->pmic_read(io->cookie, reg, &check) &&
           check == value;
}

static int v2_reset_cores(const struct i9100_mali_io *io)
{
    v2_wr(io, V2_GPU, 0x2CU, 0U);
    v2_wr(io, V2_GPU, 0x28U, 1U << 19);
    v2_wr(io, V2_GPU, 0x20U, 1U << 10);
    if (!v2_wait(io, V2_GPU, 0x24U, 1U << 19, 1U << 19, 100U))
        return 0;
    v2_wr(io, V2_GPU, 0x28U, 0x7FFFFFU);
    for (unsigned i = 0; i < I9100_MALI_MAX_PP; i++) {
        unsigned base = k_v2_pp_base[i];
        v2_wr(io, V2_GPU, base + 0x1028U, 0U);
        v2_wr(io, V2_GPU, base + 0x1020U, 0x1FFFU);
        v2_wr(io, V2_GPU, base + 0x100CU, 1U << 7);
        if (!v2_wait(io, V2_GPU, base + 0x1020U, 0x1FFFU, 1U << 12, 100U) ||
            !v2_wait(io, V2_GPU, base + 0x1008U, 1U, 0U, 100U))
            return 0;
        v2_wr(io, V2_GPU, base + 0x1024U, 0x1FFFU);
    }
    return 1;
}

static int v2_stop_bus(const struct i9100_mali_io *io)
{
    v2_wr(io, V2_GPU, 0x2CU, 0U);
    v2_wr(io, V2_GPU, 0x20U, 1U << 9);
    for (unsigned i = 0; i < I9100_MALI_MAX_PP; i++) {
        v2_wr(io, V2_GPU, k_v2_pp_base[i] + 0x1028U, 0U);
        v2_wr(io, V2_GPU, k_v2_pp_base[i] + 0x100CU, 1U);
    }
    int ok = v2_wait(io, V2_GPU, 0x68U, 1U << 2, 1U << 2, 100U);
    for (unsigned i = 0; i < I9100_MALI_MAX_PP; i++) {
        if (!v2_wait(io, V2_GPU, k_v2_pp_base[i] + 0x1008U, 1U << 4, 1U << 4, 100U))
            ok = 0;
    }
    return ok;
}

static uint32_t v2_gpu_adapter_read(void *cookie, unsigned off)
{
    const struct i9100_mali_io *io = (const struct i9100_mali_io *)cookie;
    return io->read(io->cookie, V2_GPU, off);
}

static void v2_gpu_adapter_write(void *cookie, unsigned off, uint32_t val)
{
    const struct i9100_mali_io *io = (const struct i9100_mali_io *)cookie;
    io->write(io->cookie, V2_GPU, off, val);
}

static void v2_gpu_adapter_delay(void *cookie, unsigned us)
{
    const struct i9100_mali_io *io = (const struct i9100_mali_io *)cookie;
    io->delay_us(io->cookie, us);
}

static void v2_gpu_adapter_barrier(void *cookie)
{
    const struct i9100_mali_io *io = (const struct i9100_mali_io *)cookie;
    io->barrier(io->cookie);
}

int i9100_mali_v2_exec_4pp(const struct i9100_mali_io *io,
                           const struct i9100_mali_v2_exec_params *p,
                           struct i9100_mali_v2_exec_result *out_res)
{
    struct i9100_mali_v2_exec_result res;
    res.error = 0;
    res.stop_bus_failed = 0U;
    res.gp_irq = 0U;
    res.pp_done_mask = 0U;
    res.mmu_fault_mask = 0U;
    res.clock_mhz = 0U;

    if (!io || !io->read || !io->write || !io->pmic_read || !io->pmic_write ||
        !io->delay_us || !io->barrier || !p || !p->pd_pa || (p->pd_pa & 0xFFFU) ||
        !p->plbu_start_va || p->plbu_end_va <= p->plbu_start_va ||
        !p->heap_start_va || p->heap_end_va <= p->heap_start_va ||
        !p->clear_rsw_va || !p->target_va) {
        res.error = I9100_MALI_ERR_INVAL;
        if (out_res) *out_res = res;
        return res.error;
    }

    uint8_t control = 0, voltage = 0;
    if (!io->pmic_read(io->cookie, 0x2AU, &control) || !io->pmic_read(io->cookie, 0x2BU, &voltage)) {
        res.error = -2;
        if (out_res) *out_res = res;
        return res.error;
    }
    if (voltage > 63U) {
        res.error = -3;
        if (out_res) *out_res = res;
        return res.error;
    }
    unsigned old_domain = v2_rd(io, V2_PMU, V2_DOMAIN) & 7U;
    unsigned old_status = v2_rd(io, V2_PMU, V2_DOMAIN + 4U) & 7U;
    if ((old_status != 0U && old_status != 7U) || old_domain != old_status) {
        res.error = -5;
        if (out_res) *out_res = res;
        return res.error;
    }
    unsigned old_src = v2_rd(io, V2_CMU, V2_SRC);
    unsigned old_div = v2_rd(io, V2_CMU, V2_DIV);
    unsigned old_gate = v2_rd(io, V2_CMU, V2_GATE);

    uint32_t pll = v2_rd(io, V2_CMU, 0x14108U);
    uint32_t parent = 24000000U;
    if (v2_rd(io, V2_CMU, 0x14200U) & (1U << 8)) {
        unsigned m = (pll >> 16) & 1023U;
        unsigned pd = (pll >> 8) & 63U;
        unsigned shift = pll & 7U;
        if ((pll & 0xA0000000U) != 0xA0000000U || !m || !pd) {
            res.error = -4;
            if (out_res) *out_res = res;
            return res.error;
        }
        uint64_t hz = (24000000ULL * m) / ((uint64_t)pd << (shift ? shift - 1U : 0U));
        if (hz < 100000000ULL || hz > 1600000000ULL) {
            res.error = -4;
            if (out_res) *out_res = res;
            return res.error;
        }
        parent = (uint32_t)hz;
    }
    unsigned divisor = p->use_267_mhz ? ((parent + 266999999U) / 267000000U)
                                      : ((parent + 159999999U) / 160000000U);
    if (!divisor || divisor > 16U) {
        res.error = -4;
        if (out_res) *out_res = res;
        return res.error;
    }

    int error = 0;
    int owns_hw = 0;
    if (!(control & 1U) || voltage < 4U || voltage > 9U) {
        if (!v2_pmic_set(io, 0x2BU, 7U)) { error = -2; goto restore; }
    }
    if (!v2_pmic_set(io, 0x2AU, (uint8_t)(control | 1U))) { error = -2; goto restore; }
    io->delay_us(io->cookie, 1000U);

    v2_upd(io, V2_CMU, V2_GATE, 1U, 0U);
    v2_upd(io, V2_CMU, V2_DIV, 15U, divisor - 1U);
    if (!v2_wait(io, V2_CMU, V2_DIVSTAT, 1U, 0U, 100U)) { error = -4; goto restore; }
    v2_upd(io, V2_CMU, V2_SRC, 0x101U, 0U);
    io->delay_us(io->cookie, 10U);
    if ((v2_rd(io, V2_CMU, V2_SRC) & 0x101U) || (v2_rd(io, V2_CMU, V2_DIV) & 15U) != divisor - 1U) {
        error = -4; goto restore;
    }
    v2_upd(io, V2_CMU, V2_GATE, 1U, 1U);
    res.clock_mhz = (parent / divisor + 500000U) / 1000000U;

    v2_upd(io, V2_PMU, V2_DOMAIN, 7U, 7U);
    if (!v2_wait(io, V2_PMU, V2_DOMAIN + 4U, 7U, 7U, 1000U)) { error = -5; goto restore; }
    if ((v2_rd(io, V2_GPU, 0x6CU) >> 16) != 0x0B07U) { error = -6; goto restore; }
    for (unsigned i = 0; i < I9100_MALI_MAX_PP; i++) {
        if ((v2_rd(io, V2_GPU, k_v2_pp_base[i] + 0x1000U) >> 16) != 0xCD07U) {
            error = -6; goto restore;
        }
    }
    owns_hw = 1;

    if (!v2_reset_cores(io)) { error = -8; goto restore; }

    struct i9100_mali_gpu_io gio;
    gio.cookie = (void *)io;
    gio.read = v2_gpu_adapter_read;
    gio.write = v2_gpu_adapter_write;
    gio.delay_us = v2_gpu_adapter_delay;
    gio.barrier = v2_gpu_adapter_barrier;

    error = i9100_mali_hw_l2_flush(&gio);
    if (error != I9100_MALI_OK) goto restore;
    v2_wr(io, V2_GPU, 0x101CU, 3U);
    v2_wr(io, V2_GPU, 0x1018U, 0x1CU);

    error = i9100_mali_hw_mmu_init_all(&gio, p->pd_pa);
    if (error != I9100_MALI_OK) goto restore;

    /* Stage 1: GP (VS + PLBU or PLBU-only clear) */
    io->barrier(io->cookie);
    v2_wr(io, V2_GPU, 0x00U, p->has_vs ? p->vs_start_va : 0U);
    v2_wr(io, V2_GPU, 0x04U, p->has_vs ? p->vs_end_va : 0U);
    v2_wr(io, V2_GPU, 0x08U, p->plbu_start_va);
    v2_wr(io, V2_GPU, 0x0CU, p->plbu_end_va);
    v2_wr(io, V2_GPU, 0x10U, p->heap_start_va);
    v2_wr(io, V2_GPU, 0x14U, p->heap_end_va);
    v2_wr(io, V2_GPU, 0x20U, 1U << 4);
    v2_wr(io, V2_GPU, 0x20U, p->has_vs ? 3U : 2U);

    unsigned done_bits = p->has_vs ? 3U : 2U;
    unsigned iter;
    for (iter = 0U; iter < 50000U; iter++) {
        res.gp_irq = v2_rd(io, V2_GPU, 0x24U);
        res.mmu_fault_mask = i9100_mali_hw_mmu_fault_mask(&gio, 0);
        if (res.mmu_fault_mask || (res.gp_irq & V2_GP_ERR)) {
            res.pp_err_diag = 0x11000000U | (res.gp_irq & 0xFFFFFFU);
            res.pp_err_iter = iter;
            error = res.mmu_fault_mask ? I9100_MALI_ERR_MMU_FAULT : -11;
            goto restore;
        }
        if ((res.gp_irq & done_bits) == done_bits && !(v2_rd(io, V2_GPU, 0x68U) & 10U))
            break;
        io->delay_us(io->cookie, 10U);
    }
    if (iter == 50000U) {
        res.pp_err_diag = 0x12000000U | (res.gp_irq & 0xFFFFFFU);
        res.pp_err_iter = v2_rd(io, V2_GPU, 0x68U);
        error = -11;
        goto restore;
    }
    v2_wr(io, V2_GPU, 0x28U, 0x7FFFFFU);
    error = i9100_mali_hw_l2_flush(&gio);
    if (error != I9100_MALI_OK) goto restore;

    /* Stage 2: 4-PP Hilbert Parallel Rasterization */
    for (unsigned core = 0; core < I9100_MALI_MAX_PP; core++) {
        uint32_t frame_reg[23];
        uint32_t wb0_reg[12];
        unsigned base = k_v2_pp_base[core];
        error = i9100_mali_pack_pp_frame(&p->fb, p->pp_stream_va[core],
                                         p->clear_rsw_va, p->pp_stack_va[core],
                                         p->pp_stack_size, p->clear_bgra,
                                         p->target_va, frame_reg, wb0_reg);
        if (error != I9100_MALI_OK) goto restore;
        for (unsigned n = 0; n < 23U; n++)
            v2_wr(io, V2_GPU, base + n * 4U, frame_reg[n]);
        for (unsigned n = 0; n < 12U; n++) {
            v2_wr(io, V2_GPU, base + 0x100U + n * 4U, wb0_reg[n]);
            v2_wr(io, V2_GPU, base + 0x200U + n * 4U, 0U);
            v2_wr(io, V2_GPU, base + 0x300U + n * 4U, 0U);
        }
    }
    io->barrier(io->cookie);
    for (unsigned core = 0; core < I9100_MALI_MAX_PP; core++)
        v2_wr(io, V2_GPU, k_v2_pp_base[core] + 0x100CU, 1U << 6);

    for (iter = 0U; iter < 50000U; iter++) {
        res.mmu_fault_mask = i9100_mali_hw_mmu_fault_mask(&gio, 0);
        if (res.mmu_fault_mask) { error = I9100_MALI_ERR_MMU_FAULT; goto restore; }
        for (unsigned core = 0; core < I9100_MALI_MAX_PP; core++) {
            if (res.pp_done_mask & (1U << core)) continue;
            unsigned base = k_v2_pp_base[core];
            uint32_t pp_irq = v2_rd(io, V2_GPU, base + 0x1020U);
            if (pp_irq & V2_PP_ERR) {
                res.pp_err_diag = (core << 28) | ((res.pp_done_mask & 0xFU) << 24) | (pp_irq & 0xFFFFFFU);
                res.pp_err_iter = iter;
                error = -12;
                goto restore;
            }
            if ((pp_irq & 1U) && !(v2_rd(io, V2_GPU, base + 0x1008U) & 1U))
                res.pp_done_mask |= (1U << core);
        }
        if (res.pp_done_mask == 0xFU)
            break;
        io->delay_us(io->cookie, 10U);
    }
    if (res.pp_done_mask != 0xFU) {
        res.pp_err_diag = 0xF0000000U | ((res.pp_done_mask & 0xFU) << 24) | (v2_rd(io, V2_GPU, k_v2_pp_base[0] + 0x1008U) & 0xFFFFFFU);
        res.pp_err_iter = iter;
        error = -12;
        goto restore;
    }

    for (unsigned core = 0; core < I9100_MALI_MAX_PP; core++)
        v2_wr(io, V2_GPU, k_v2_pp_base[core] + 0x1024U, 0x1FFFU);
    error = i9100_mali_hw_l2_flush(&gio);
    io->barrier(io->cookie);

restore:
    if (owns_hw && !v2_stop_bus(io)) {
        res.stop_bus_failed = 1U;
        if (!error) error = I9100_MALI_ERR_QUARANTINED;
    } else {
        v2_upd(io, V2_PMU, V2_DOMAIN, 7U, 0U);
        if (v2_wait(io, V2_PMU, V2_DOMAIN + 4U, 7U, 0U, 1000U)) {
            v2_upd(io, V2_CMU, V2_GATE, 1U, 0U);
            v2_upd(io, V2_CMU, V2_SRC, 0x101U, old_src);
            v2_upd(io, V2_CMU, V2_DIV, 15U, old_div);
            (void)v2_wait(io, V2_CMU, V2_DIVSTAT, 1U, 0U, 100U);
            (void)v2_pmic_set(io, 0x2AU, (uint8_t)(control & ~1U));
            (void)v2_pmic_set(io, 0x2BU, voltage);
            (void)v2_pmic_set(io, 0x2AU, control);
            v2_upd(io, V2_CMU, V2_GATE, 1U, old_gate);
            v2_upd(io, V2_PMU, V2_DOMAIN, 7U, old_domain);
            (void)v2_wait(io, V2_PMU, V2_DOMAIN + 4U, 7U, old_status, 1000U);
        } else {
            v2_upd(io, V2_CMU, V2_GATE, 1U, 0U);
        }
    }

    res.error = error;
    if (out_res) *out_res = res;
    return error;
}

/* Wave 119B: Persistent warm Mali-400 MP4 power-up / power-down / fast-path exec.
 * Keeps MAX8997 BUCK2 + CMU 267MHz + PMU G3D domain warm across consecutive GPU jobs
 * so each GP+4PP pass runs in ~1-2ms instead of ~18ms, while powering completely off
 * on idle timeout, client close, or any hardware error. */
int i9100_mali_v2_power_up(const struct i9100_mali_io *io,
                           uint32_t use_267_mhz,
                           uint32_t pd_pa,
                           struct i9100_mali_v2_warm_state *ws)
{
    if (!io || !io->read || !io->write || !io->pmic_read || !io->pmic_write ||
        !io->delay_us || !io->barrier || !ws || !pd_pa || (pd_pa & 0xFFFU)) {
        return I9100_MALI_ERR_INVAL;
    }
    if (ws->powered) {
        return I9100_MALI_OK;
    }
    uint8_t control = 0, voltage = 0;
    if (!io->pmic_read(io->cookie, 0x2AU, &control) || !io->pmic_read(io->cookie, 0x2BU, &voltage))
        return -2;
    if (voltage > 63U)
        return -3;
    unsigned old_domain = v2_rd(io, V2_PMU, V2_DOMAIN) & 7U;
    unsigned old_status = v2_rd(io, V2_PMU, V2_DOMAIN + 4U) & 7U;
    if ((old_status != 0U && old_status != 7U) || old_domain != old_status)
        return -5;
    unsigned old_src = v2_rd(io, V2_CMU, V2_SRC);
    unsigned old_div = v2_rd(io, V2_CMU, V2_DIV);
    unsigned old_gate = v2_rd(io, V2_CMU, V2_GATE);

    uint32_t pll = v2_rd(io, V2_CMU, 0x14108U);
    uint32_t parent = 24000000U;
    if (v2_rd(io, V2_CMU, 0x14200U) & (1U << 8)) {
        unsigned m = (pll >> 16) & 1023U;
        unsigned pd = (pll >> 8) & 63U;
        unsigned shift = pll & 7U;
        if ((pll & 0xA0000000U) != 0xA0000000U || !m || !pd)
            return -4;
        uint64_t hz = (24000000ULL * m) / ((uint64_t)pd << (shift ? shift - 1U : 0U));
        if (hz < 100000000ULL || hz > 1600000000ULL)
            return -4;
        parent = (uint32_t)hz;
    }
    unsigned divisor = use_267_mhz ? ((parent + 266999999U) / 267000000U)
                                   : ((parent + 159999999U) / 160000000U);
    if (!divisor || divisor > 16U)
        return -4;

    ws->old_control = control;
    ws->old_voltage = voltage;
    ws->old_domain  = old_domain;
    ws->old_status  = old_status;
    ws->old_src     = old_src;
    ws->old_div     = old_div;
    ws->old_gate    = old_gate;
    ws->use_267_mhz = use_267_mhz;
    ws->pd_pa       = pd_pa;

    int error = 0;
    int owns_hw = 0;
    if (!(control & 1U) || voltage < 4U || voltage > 9U) {
        if (!v2_pmic_set(io, 0x2BU, 7U)) { error = -2; goto fail; }
    }
    if (!v2_pmic_set(io, 0x2AU, (uint8_t)(control | 1U))) { error = -2; goto fail; }
    io->delay_us(io->cookie, 1000U);

    v2_upd(io, V2_CMU, V2_GATE, 1U, 0U);
    v2_upd(io, V2_CMU, V2_DIV, 15U, divisor - 1U);
    if (!v2_wait(io, V2_CMU, V2_DIVSTAT, 1U, 0U, 100U)) { error = -4; goto fail; }
    v2_upd(io, V2_CMU, V2_SRC, 0x101U, 0U);
    io->delay_us(io->cookie, 10U);
    if ((v2_rd(io, V2_CMU, V2_SRC) & 0x101U) || (v2_rd(io, V2_CMU, V2_DIV) & 15U) != divisor - 1U) {
        error = -4; goto fail;
    }
    v2_upd(io, V2_CMU, V2_GATE, 1U, 1U);
    ws->clock_mhz = (parent / divisor + 500000U) / 1000000U;

    v2_upd(io, V2_PMU, V2_DOMAIN, 7U, 7U);
    if (!v2_wait(io, V2_PMU, V2_DOMAIN + 4U, 7U, 7U, 1000U)) { error = -5; goto fail; }
    if ((v2_rd(io, V2_GPU, 0x6CU) >> 16) != 0x0B07U) { error = -6; goto fail; }
    for (unsigned i = 0; i < I9100_MALI_MAX_PP; i++) {
        if ((v2_rd(io, V2_GPU, k_v2_pp_base[i] + 0x1000U) >> 16) != 0xCD07U) {
            error = -6; goto fail;
        }
    }
    owns_hw = 1;

    if (!v2_reset_cores(io)) { error = -8; goto fail; }
    {
        struct i9100_mali_gpu_io gio = { (void *)io, v2_gpu_adapter_read, v2_gpu_adapter_write,
                                         v2_gpu_adapter_delay, v2_gpu_adapter_barrier };
        error = i9100_mali_hw_l2_flush(&gio);
        if (error != I9100_MALI_OK) goto fail;
        v2_wr(io, V2_GPU, 0x101CU, 3U);
        v2_wr(io, V2_GPU, 0x1018U, 0x1CU);
        error = i9100_mali_hw_mmu_init_all(&gio, pd_pa);
        if (error != I9100_MALI_OK) goto fail;
    }
    ws->powered = 1U;
    return I9100_MALI_OK;

fail:
    if (owns_hw && !v2_stop_bus(io)) {
        return I9100_MALI_ERR_QUARANTINED;
    }
    v2_upd(io, V2_PMU, V2_DOMAIN, 7U, 0U);
    if (v2_wait(io, V2_PMU, V2_DOMAIN + 4U, 7U, 0U, 1000U)) {
        v2_upd(io, V2_CMU, V2_GATE, 1U, 0U);
        v2_upd(io, V2_CMU, V2_SRC, 0x101U, old_src);
        v2_upd(io, V2_CMU, V2_DIV, 15U, old_div);
        (void)v2_wait(io, V2_CMU, V2_DIVSTAT, 1U, 0U, 100U);
        (void)v2_pmic_set(io, 0x2AU, (uint8_t)(control & ~1U));
        (void)v2_pmic_set(io, 0x2BU, voltage);
        (void)v2_pmic_set(io, 0x2AU, control);
        v2_upd(io, V2_CMU, V2_GATE, 1U, old_gate);
        v2_upd(io, V2_PMU, V2_DOMAIN, 7U, old_domain);
        (void)v2_wait(io, V2_PMU, V2_DOMAIN + 4U, 7U, old_status, 1000U);
    } else {
        v2_upd(io, V2_CMU, V2_GATE, 1U, 0U);
    }
    ws->powered = 0U;
    return error;
}

int i9100_mali_v2_power_down(const struct i9100_mali_io *io,
                             struct i9100_mali_v2_warm_state *ws,
                             uint32_t *out_stop_bus_failed)
{
    if (out_stop_bus_failed) *out_stop_bus_failed = 0U;
    if (!io || !ws) return I9100_MALI_ERR_INVAL;
    if (!ws->powered) return I9100_MALI_OK;
    if (!v2_stop_bus(io)) {
        if (out_stop_bus_failed) *out_stop_bus_failed = 1U;
        ws->powered = 0U;
        return I9100_MALI_ERR_QUARANTINED;
    }
    v2_upd(io, V2_PMU, V2_DOMAIN, 7U, 0U);
    if (v2_wait(io, V2_PMU, V2_DOMAIN + 4U, 7U, 0U, 1000U)) {
        v2_upd(io, V2_CMU, V2_GATE, 1U, 0U);
        v2_upd(io, V2_CMU, V2_SRC, 0x101U, ws->old_src);
        v2_upd(io, V2_CMU, V2_DIV, 15U, ws->old_div);
        (void)v2_wait(io, V2_CMU, V2_DIVSTAT, 1U, 0U, 100U);
        (void)v2_pmic_set(io, 0x2AU, (uint8_t)(ws->old_control & ~1U));
        (void)v2_pmic_set(io, 0x2BU, ws->old_voltage);
        (void)v2_pmic_set(io, 0x2AU, ws->old_control);
        v2_upd(io, V2_CMU, V2_GATE, 1U, ws->old_gate);
        v2_upd(io, V2_PMU, V2_DOMAIN, 7U, ws->old_domain);
        (void)v2_wait(io, V2_PMU, V2_DOMAIN + 4U, 7U, ws->old_status, 1000U);
    } else {
        v2_upd(io, V2_CMU, V2_GATE, 1U, 0U);
    }
    ws->powered = 0U;
    return I9100_MALI_OK;
}

int i9100_mali_v2_exec_4pp_warm(const struct i9100_mali_io *io,
                                struct i9100_mali_v2_warm_state *ws,
                                const struct i9100_mali_v2_exec_params *p,
                                struct i9100_mali_v2_exec_result *out_res)
{
    struct i9100_mali_v2_exec_result res;
    res.error = 0;
    res.stop_bus_failed = 0U;
    res.gp_irq = 0U;
    res.pp_done_mask = 0U;
    res.mmu_fault_mask = 0U;
    res.clock_mhz = 0U;
    res.pp_err_diag = 0U;
    res.pp_err_iter = 0U;

    if (!io || !io->read || !io->write || !io->pmic_read || !io->pmic_write ||
        !io->delay_us || !io->barrier || !ws || !p || !p->pd_pa || (p->pd_pa & 0xFFFU) ||
        !p->plbu_start_va || p->plbu_end_va <= p->plbu_start_va ||
        !p->heap_start_va || p->heap_end_va <= p->heap_start_va ||
        !p->clear_rsw_va || !p->target_va) {
        res.error = I9100_MALI_ERR_INVAL;
        if (out_res) *out_res = res;
        return res.error;
    }

    int error = 0;
    int was_warm = ws->powered ? 1 : 0;
    if (!was_warm) {
        error = i9100_mali_v2_power_up(io, p->use_267_mhz, p->pd_pa, ws);
        if (error != I9100_MALI_OK) {
            if (error == I9100_MALI_ERR_QUARANTINED) res.stop_bus_failed = 1U;
            res.error = error;
            if (out_res) *out_res = res;
            return error;
        }
    }
    res.clock_mhz = ws->clock_mhz;

    struct i9100_mali_gpu_io gio = { (void *)io, v2_gpu_adapter_read, v2_gpu_adapter_write,
                                     v2_gpu_adapter_delay, v2_gpu_adapter_barrier };
    if (was_warm) {
        if (!v2_reset_cores(io)) { error = -8; goto fail_down; }
        /* Wave 119C: Flush L2 and hard-reset/re-enable all 5 MMUs (~15us, 0 I2C) so
         * newly allocated/freed PDEs after sleep/wake BO churn never hit stale DTE cache. */
        error = i9100_mali_hw_l2_flush(&gio);
        if (error != I9100_MALI_OK) goto fail_down;
        v2_wr(io, V2_GPU, 0x101CU, 3U);
        v2_wr(io, V2_GPU, 0x1018U, 0x1CU);
        error = i9100_mali_hw_mmu_init_all(&gio, p->pd_pa);
        if (error != I9100_MALI_OK) goto fail_down;
    }

    /* Stage 1: GP (VS + PLBU) */
    io->barrier(io->cookie);
    v2_wr(io, V2_GPU, 0x00U, p->has_vs ? p->vs_start_va : 0U);
    v2_wr(io, V2_GPU, 0x04U, p->has_vs ? p->vs_end_va : 0U);
    v2_wr(io, V2_GPU, 0x08U, p->plbu_start_va);
    v2_wr(io, V2_GPU, 0x0CU, p->plbu_end_va);
    v2_wr(io, V2_GPU, 0x10U, p->heap_start_va);
    v2_wr(io, V2_GPU, 0x14U, p->heap_end_va);
    v2_wr(io, V2_GPU, 0x20U, 1U << 4);
    v2_wr(io, V2_GPU, 0x20U, p->has_vs ? 3U : 2U);

    unsigned done_bits = p->has_vs ? 3U : 2U;
    unsigned iter;
    for (iter = 0U; iter < 100000U; iter++) {
        res.gp_irq = v2_rd(io, V2_GPU, 0x24U);
        res.mmu_fault_mask = i9100_mali_hw_mmu_fault_mask(&gio, 0);
        if (res.mmu_fault_mask || (res.gp_irq & V2_GP_ERR)) {
            res.pp_err_diag = 0x11000000U | (res.gp_irq & 0xFFFFFFU);
            res.pp_err_iter = iter;
            error = res.mmu_fault_mask ? I9100_MALI_ERR_MMU_FAULT : -11;
            goto fail_down;
        }
        if ((res.gp_irq & done_bits) == done_bits && !(v2_rd(io, V2_GPU, 0x68U) & 10U))
            break;
        io->delay_us(io->cookie, 2U);
    }
    if (iter == 100000U) {
        res.pp_err_diag = 0x12000000U | (res.gp_irq & 0xFFFFFFU);
        res.pp_err_iter = v2_rd(io, V2_GPU, 0x68U);
        error = -11;
        goto fail_down;
    }
    v2_wr(io, V2_GPU, 0x28U, 0x7FFFFFU);
    error = i9100_mali_hw_l2_flush(&gio);
    if (error != I9100_MALI_OK) goto fail_down;

    /* Stage 2: 4-PP Hilbert Parallel Rasterization */
    for (unsigned core = 0; core < I9100_MALI_MAX_PP; core++) {
        uint32_t frame_reg[23];
        uint32_t wb0_reg[12];
        unsigned base = k_v2_pp_base[core];
        error = i9100_mali_pack_pp_frame(&p->fb, p->pp_stream_va[core],
                                         p->clear_rsw_va, p->pp_stack_va[core],
                                         p->pp_stack_size, p->clear_bgra,
                                         p->target_va, frame_reg, wb0_reg);
        if (error != I9100_MALI_OK) goto fail_down;
        for (unsigned n = 0; n < 23U; n++)
            v2_wr(io, V2_GPU, base + n * 4U, frame_reg[n]);
        for (unsigned n = 0; n < 12U; n++) {
            v2_wr(io, V2_GPU, base + 0x100U + n * 4U, wb0_reg[n]);
            v2_wr(io, V2_GPU, base + 0x200U + n * 4U, 0U);
            v2_wr(io, V2_GPU, base + 0x300U + n * 4U, 0U);
        }
    }
    io->barrier(io->cookie);
    for (unsigned core = 0; core < I9100_MALI_MAX_PP; core++)
        v2_wr(io, V2_GPU, k_v2_pp_base[core] + 0x100CU, 1U << 6);

    for (iter = 0U; iter < 100000U; iter++) {
        res.mmu_fault_mask = i9100_mali_hw_mmu_fault_mask(&gio, 0);
        if (res.mmu_fault_mask) { error = I9100_MALI_ERR_MMU_FAULT; goto fail_down; }
        for (unsigned core = 0; core < I9100_MALI_MAX_PP; core++) {
            if (res.pp_done_mask & (1U << core)) continue;
            unsigned base = k_v2_pp_base[core];
            uint32_t pp_irq = v2_rd(io, V2_GPU, base + 0x1020U);
            if (pp_irq & V2_PP_ERR) {
                res.pp_err_diag = (core << 28) | ((res.pp_done_mask & 0xFU) << 24) | (pp_irq & 0xFFFFFFU);
                res.pp_err_iter = iter;
                error = -12;
                goto fail_down;
            }
            if ((pp_irq & 1U) && !(v2_rd(io, V2_GPU, base + 0x1008U) & 1U))
                res.pp_done_mask |= (1U << core);
        }
        if (res.pp_done_mask == 0xFU)
            break;
        io->delay_us(io->cookie, 2U);
    }
    if (res.pp_done_mask != 0xFU) {
        res.pp_err_diag = 0xF0000000U | ((res.pp_done_mask & 0xFU) << 24) | (v2_rd(io, V2_GPU, k_v2_pp_base[0] + 0x1008U) & 0xFFFFFFU);
        res.pp_err_iter = iter;
        error = -12;
        goto fail_down;
    }

    for (unsigned core = 0; core < I9100_MALI_MAX_PP; core++)
        v2_wr(io, V2_GPU, k_v2_pp_base[core] + 0x1024U, 0x1FFFU);
    error = i9100_mali_hw_l2_flush(&gio);
    if (error != I9100_MALI_OK) goto fail_down;
    io->barrier(io->cookie);

    res.error = 0;
    if (out_res) *out_res = res;
    return 0;

fail_down:
    {
        uint32_t sb_fail = 0U;
        (void)i9100_mali_v2_power_down(io, ws, &sb_fail);
        if (sb_fail) {
            res.stop_bus_failed = 1U;
            if (!error) error = I9100_MALI_ERR_QUARANTINED;
        }
    }
    res.error = error;
    if (out_res) *out_res = res;
    return error;
}
