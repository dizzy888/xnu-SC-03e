/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SC03E_AUDIO_H
#define SC03E_AUDIO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct sc03e_audio_diag_state {
    uint32_t initialized;
    uint32_t wm1811_ok;
    uint32_t i2s0_ok;
    uint32_t wm1811_id;
    uint32_t i2c_mode;   /* 0=HW I2C4, 1=BB GPB0/1, 2=BB GPB1/0 */
    uint32_t volume;     /* 0..100 */
    uint32_t hp_jack;    /* 1=headphone plugged */
    uint32_t running;    /* 1=IOAudio2Device streaming */
    uint32_t clients;    /* IOAudio2DeviceUserClient opens */
    uint32_t start_cnt;  /* StartIO count */
    uint32_t frames_tx;  /* Total stereo frames pushed to I2S0 */
    uint32_t ctrl_sets;  /* SetControlValue count */
    uint32_t multi_sets; /* SetMultiControlValue count */
    uint32_t last_cid;   /* Last control ID set */
    uint32_t last_val;   /* Last control value set */
    uint32_t last_sel;   /* Last externalMethod selector */
    uint32_t hist_idx;
    uint32_t hist[8];    /* (cid << 16) | (val & 0xFFFF) */
};

extern volatile struct sc03e_audio_diag_state sc03e_audio_diag_info;

int      sc03e_audio_hw_init(void);
int      sc03e_audio_set_volume(uint8_t vol_0_100);
void     sc03e_i2s0_set_active(int active);
uint32_t sc03e_i2s0_push_frames(const uint32_t *frames, uint32_t count);
uint32_t sc03e_i2s0_tx_count(void);
int      sc03e_audio_beep(uint16_t hz, uint16_t ms);
unsigned sc03e_audio_format_diag(char *out, unsigned cap);

#ifdef __cplusplus
}
#endif

#endif /* SC03E_AUDIO_H */
