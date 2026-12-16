#ifndef _HUB75_H_
#define _HUB75_H_
void conv_32x16(const uint8_t *tiled, const uint8_t *tiled_c,
                 int width, int height, int pitch_tiled,
                 int pitch_raster, uint8_t *raster);
void conv_16x32(const uint8_t *tiled, const uint8_t *tiled_c,
                int width, int height, int pitch_tiled,
                int pitch_raster, uint8_t *raster);				 
#endif