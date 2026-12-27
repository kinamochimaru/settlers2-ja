#include <stdint.h>
/* 字幕を書き込んだ動画を返す（free で解放する）。対象と違う形なら NULL */
uint8_t *smk_subtitle(const uint8_t *in, uint32_t len, const uint8_t *sub, uint32_t slen, uint32_t *outlen);
