#ifndef SOUNDSYS_HPP
#define SOUNDSYS_HPP

#include <stdint.h>

class SoundSYS {
public:
    enum Material { MAT_NONE, MAT_GRASS, MAT_STONE };

    // argv0: path of EBOOT.PBP (argv[0]); music is read from "<its folder>/music/"
    static void Init(const char* argv0 = nullptr);
    static void Term(void);

    static Material materialOf(uint8_t blockId);
    static void PlayBlock(uint8_t blockId);
    static void breakplace(Material m);
    static void playClick(void);
};

#endif