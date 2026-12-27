# Audio

The soundtrack is a 60-second looping render of the original game's piano music scheduler, using its embedded piano samples. This build repeats one rendered variation. The original scheduler chooses variations dynamically. The render includes a low-pass filter and a mono room reverb based on the original music bus.

Piano samples: Salamander Grand Piano V3 by Alexander Holm, CC BY 3.0 (https://creativecommons.org/licenses/by/3.0/). The samples were decoded, pitched, mixed and rendered to 32 kHz mono PCM for the 3DS port.

Music plays on a separate channel from the cut reactions. The music is set to 45% channel volume. The game prefers CSND and falls back to DSP. Outside a cut, R+X previews the scream and L+R+X switches audio backends when available.

DSP playback may require your own 3DS DSP firmware at sdmc/3ds/dspfirm.cdc in Azahar's user directory.

Footsteps: the original browser game’s step recipe, adapted for the entrance jog. Three variations use separate effect channels.
