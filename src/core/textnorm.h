/* etapa-94: a stream's words read the way a person reads them: styled letters (𝟒𝐊, 𝐃𝐮𝐛𝐥𝐚𝐝𝐨, ⁴ᴷ, ＷＥＢ, Ⓗⓓⓡ)
   turned into plain ones, ASCII lowered; anything else (accents, flags, emoji) kept as it came */
#ifndef SB_TEXTNORM_H
#define SB_TEXTNORM_H
#include <stddef.h>
void sb_plain_lower(const char *in, char *out, size_t cap);
#endif
