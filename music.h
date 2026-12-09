#ifndef MUSIC_H
#define MUSIC_H
#include <stdint.h>
/* tiny chiptune synth: track 0 = menu/world (calm), track 1 = fight (fast); track<0 = silence */
void music_render(int16_t *out,int frames,int track);   /* 48 kHz, interleaved stereo S16 */
#endif
